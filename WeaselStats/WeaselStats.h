#pragma once
#include <windows.h>
#include <string>
#include <fstream>
    #include <filesystem>
    #include <system_error>   // std::error_code（Flush 原子 rename 用）
    #include <deque>
    #include <vector>
    #include <mutex>
    #include <cstdio>
    #include <WeaselUtility.h>  // WeaselUserDataPath()

// 输入统计（Phase A 起）：进程内全局单例，复用 RimeWithWeasel 的上屏落点。
// 单例采用类内 inline 成员函数 + 函数内 static（跨 TU 共享同一实例，同 WeaselUndo.h 模式）。
// A1 最小闭环：仅统计 total。A2：逐 Unicode 码点分类 5 桶（汉字/英文/数字/标点/其他）+ 派生 total。
// 后续 A3..A6 在此文件增量扩展（载入 / 时段 / 速度 / 日期滚动），逐步 build + 测试。
class WeaselStats {
public:
    static WeaselStats& instance() {
        static WeaselStats inst;
        return inst;
    }

    // 每次上屏调用：按 Unicode 码点逐字分类累加 5 桶。
    // 代理对解码为 1 个码点（Ext-B 生僻字算 1 个 chinese，而非 UTF-16 的 2 单元）。
    // 调用点不变：commit 路径传整串 wstring；ascii 透传路径传单字符 wstring，均逐码点分类。
    void Add(const std::wstring& text) {
        std::lock_guard<std::mutex> lk(m_mtx);  // A6：跨线程（Add/Flush）保护 current+history+rollover
        RolloverIfNeeded();      // A6：跨日则先把当日归档进 history，再清零
        int hour = CurrentHour();  // A4：捕获本次上屏的本地小时（0-23）
        int n = 0, cn = 0;  // A5：本次上屏码点数 / 汉字数，用于打字速度
        for (size_t i = 0; i < text.size();) {
            unsigned cp = DecodeCodePoint(text, i);
            switch (Classify(cp)) {
                case kChinese: m_chinese++; ++cn; break;
                case kEnglish: m_english++; break;
                case kDigit:   m_digit++;   break;
                case kPunct:   m_punct++;   break;
                default:       m_other++;   break;
            }
            ++m_total;
            ++m_hourly[hour];   // A4：时段分布，按码点计入当前小时桶
            ++n;
        }
        UpdateSpeed(n, cn);  // A5：固定 30s 窗口算两种 CPM + 各自当日最快
        m_dirty = true;
    }

    // A7：记录一次更正（退格键或撤回功能），n = 更正字符数（中英文不区分，一律 -10 等效当量）。
    // 累计 m_corrected_chars（净录入字数 = total - corrected_chars）；并按当前时刻向速度窗口 push
    // 惩罚样本，使窗口净当量 = 上屏 - 10×更正。跨线程：UndoLast（热键线程）与 ProcessKeyEvent
    // （RimeWithWeasel 线程）均可能调用，故加锁 + rollover（与 Add 同保护）。
    void Correct(int n) {
        if (n <= 0) return;
        std::lock_guard<std::mutex> lk(m_mtx);
        RolloverIfNeeded();
        m_corrected_chars += n;
        unsigned long long now = ::GetTickCount64();
        m_recent.push_back({now, 0, 0, n});  // 更正样本：上屏/汉字=0，corr=n
        RecomputeSpeed();
        m_dirty = true;
    }

    // 落盘：dirty 为 false 时跳过，减少无谓写盘。JSON 含 version + 5 桶 + total（A2）。
    // JSON 全 ASCII（数字 + 引出的 key），故直接用 std::string 拼，无需宽字符转换。
    // 三序列为派生视图：汉字=chinese，其他=english+digit+punct+other，总=total；严格 汉字+其他=总。
    // B2：把当前今日快照拷贝出来（加锁，不触发跨日归档），供托盘菜单/tooltip 读取。
    struct Snapshot {
        std::string date;
        long long chinese = 0, english = 0, digit = 0, punct = 0, other = 0, total = 0;
        long long netTotal = 0, correctedChars = 0;
        long long maxSpeed = 0, maxSpeedChinese = 0, maxSpeedNet = 0, maxSpeedNetCn = 0;
        int hourly[24] = {0};
    };
    void SnapshotCurrent(Snapshot& out) {
        std::lock_guard<std::mutex> lk(m_mtx);
        out.date = m_today;
        out.chinese = m_chinese; out.english = m_english; out.digit = m_digit;
        out.punct = m_punct; out.other = m_other;
        out.total = m_total;
        out.netTotal = m_total - m_corrected_chars;
        out.correctedChars = m_corrected_chars;
        out.maxSpeed = m_maxSpeedCPM; out.maxSpeedChinese = m_maxSpeedCPMCn;
        out.maxSpeedNet = m_maxSpeedNet; out.maxSpeedNetCn = m_maxSpeedNetCn;
        for (int h = 0; h < 24; ++h) out.hourly[h] = m_hourly[h];
    }

    // 托盘菜单「删除指定时段数据」：删除今日 [h1, h2]（含首尾）小时段的输入记录，
    // 返回删除的码点数（0 表示该时段无记录，未做修改）。只处理今日——历史日没有
    // 小时分布，跨日时先按 RolloverIfNeeded 归档再删。
    // 5 桶没有小时维度，无法精确扣除 → 按删除占比等比例扣减，floor 余差从最大桶补扣，
    // 保持「Σ5桶 == total == Σhourly」不变量（与 weasel_stats_tools/delete_stats.py 同一算法）。
    // 更正字数无小时维度，保持不变（净录入 = total - correctedChars 随之重算）。
    // 最快速度是全天 30s 窗口的峰值，无法按小时拆分：reset_speed=true 时清零当日峰值并
    // 清空速度窗口（避免窗口内旧样本在下一次 Add 时把峰值重新抬回去）；false 时原样保留。
    long long DeleteHourRange(int h1, int h2, bool reset_speed) {
        std::lock_guard<std::mutex> lk(m_mtx);
        RolloverIfNeeded();
        return DeleteHourRangeLocked(h1, h2, reset_speed);
    }

    // 删除结果（托盘菜单据 found/wholeDay 组织提示文案）。
    struct DeleteResult {
        bool found = false;       // 该日期是否存在记录
        bool whole_day = false;   // 是否整日删除（历史日只有日级聚合，只能整日删）
        long long removed = 0;    // 删除的码点数
        long long new_total = 0;  // 删除后该日（或今日）剩余总录入
        long long old_total = 0;  // 删除前总录入
    };

    // 按日期删除任意一天的输入记录。
    //   date 为 "YYYY-MM-DD"（与落盘格式一致）；
    //   命中今日（会先 RolloverIfNeeded，避免删到刚跨日的旧日）→ 按 [h1,h2] 小时段删；
    //   命中历史日 → 该日只有日级聚合（无 hourly），只能整日删除，whole_day=true；
    //   均未命中 → found=false，不做修改。
    // reset_speed 仅在删今日时生效（历史日的峰值随整日记录一起消失）。
    DeleteResult DeleteByDate(const std::string& date, int h1, int h2,
                              bool reset_speed) {
        std::lock_guard<std::mutex> lk(m_mtx);
        RolloverIfNeeded();
        DeleteResult r;
        if (h1 > h2) { int t = h1; h1 = h2; h2 = t; }  // 先归一化，供 whole_day 判定
        if (h1 < 0) h1 = 0;
        if (h2 > 23) h2 = 23;
        if (date == m_today) {
            r.found = true;
            r.old_total = m_total;
            r.removed = DeleteHourRangeLocked(h1, h2, reset_speed);
            r.new_total = m_total;
            r.whole_day = (h1 <= 0 && h2 >= 23);  // 0~23 视作整日，便于文案区分
            return r;
        }
        for (size_t i = 0; i < m_history.size(); ++i) {
            if (m_history[i].date != date) continue;
            r.found = true;
            r.whole_day = true;
            r.removed = m_history[i].total;
            r.old_total = m_history[i].total;
            r.new_total = 0;
            m_history.erase(m_history.begin() + static_cast<std::ptrdiff_t>(i));
            m_dirty = true;
            return r;
        }
        return r;  // 未命中：found=false
    }
private:
    // 加锁版核心实现：调用方须已持有 m_mtx 且已执行 RolloverIfNeeded。
    // 今日按小时段的等比扣减算法在这里，历史日整日删除见 DeleteByDate。
    long long DeleteHourRangeLocked(int h1, int h2, bool reset_speed) {
        if (h1 > h2) { int t = h1; h1 = h2; h2 = t; }   // 倒序输入自动交换
        if (h1 < 0) h1 = 0;
        if (h2 > 23) h2 = 23;
        long long removed = 0;
        for (int h = h1; h <= h2; ++h) removed += m_hourly[h];
        if (removed <= 0) return 0;
        long long old_total = m_total;
        long long new_total = old_total - removed;
        if (new_total < 0) new_total = 0;               // 理论不触发（Σhourly == total）
        long long b[5] = { m_chinese, m_english, m_digit, m_punct, m_other };
        long long bsum = 0;
        for (int k = 0; k < 5; ++k) bsum += b[k];
        if (bsum > 0) {
            for (int k = 0; k < 5; ++k) {
                long long cut = b[k] * removed / bsum;  // 等比例扣减（floor）
                if (cut > b[k]) cut = b[k];             // 防御：扣到不小于 0
                b[k] -= cut;
            }
            long long sum = 0;                          // floor 余差 → 从最大桶补扣
            for (int k = 0; k < 5; ++k) sum += b[k];
            long long drift = sum - new_total;
            while (drift > 0) {
                int big = 0;
                for (int k = 1; k < 5; ++k) if (b[k] > b[big]) big = k;
                if (b[big] <= 0) break;                 // 全为 0 时放弃（极端脏数据兜底）
                --b[big];
                --drift;
            }
        }
        m_chinese = b[0]; m_english = b[1]; m_digit = b[2]; m_punct = b[3]; m_other = b[4];
        m_total = new_total;
        for (int h = h1; h <= h2; ++h) m_hourly[h] = 0;
        if (reset_speed) {
            m_maxSpeedCPM = m_maxSpeedCPMCn = 0;
            m_maxSpeedNet = m_maxSpeedNetCn = 0;
            m_recent.clear();   // 窗口样本同属被清理时段，避免下次 Add 重算时峰值回弹
        }
        m_dirty = true;
        return removed;
    }

public:
    // 只读：列出 history 里已有的全部日期（供菜单提示“哪些天有记录”）。
    std::vector<std::string> HistoryDates() {
        std::lock_guard<std::mutex> lk(m_mtx);
        std::vector<std::string> out;
        out.reserve(m_history.size());
        for (const auto& r : m_history) out.push_back(r.date);
        return out;
    }

    void Flush() {
        std::unique_lock<std::mutex> lk(m_mtx);  // A6：与 Add 共用锁，保证快照一致
        if (!m_dirty) return;                     // 无新数据则跳过写盘（与注释一致，减少无谓 I/O）
        RolloverIfNeeded();      // A6：落盘前也检查跨日（覆盖服务空闲跨午夜的情形）
        // A4：先拼 24 小时桶数组串
        std::string hourly_str;
        for (int h = 0; h < 24; ++h) {
            if (h) hourly_str += ',';
            hourly_str += std::to_string(m_hourly[h]);
        }
        // A6：拼 history 数组串（日级记录：汉字/其他/总 + 各日最快速度）
        std::string hist_str;
        for (size_t k = 0; k < m_history.size(); ++k) {
            const DayRecord& r = m_history[k];
            if (k) hist_str += ",\n";
            hist_str += "    { \"date\": \"" + r.date + "\", \"chinese\": " + std::to_string(r.chinese) +
                        ", \"other\": " + std::to_string(r.other) +
                        ", \"total\": " + std::to_string(r.total) +
                        ", \"netTotal\": " + std::to_string(r.netTotal) +
                        ", \"correctedChars\": " + std::to_string(r.correctedChars) +
                        ", \"maxSpeed\": " + std::to_string(r.maxSpeed) +
                        ", \"maxSpeedChinese\": " + std::to_string(r.maxSpeedChinese) +
                        ", \"maxSpeedNet\": " + std::to_string(r.maxSpeedNet) +
                        ", \"maxSpeedNetCn\": " + std::to_string(r.maxSpeedNetCn) + " }";
        }
        std::filesystem::path path = WeaselUserDataPath() / L"weasel_stats.json";
        std::string json =
            "{\n"
            "  \"version\": 1,\n"
            "  \"current\": {\n"
            "    \"date\": \"" + m_today + "\",\n"
            "    \"chinese\": " + std::to_string(m_chinese) + ",\n"
            "    \"english\": " + std::to_string(m_english) + ",\n"
            "    \"digit\": "   + std::to_string(m_digit)   + ",\n"
            "    \"punct\": "   + std::to_string(m_punct)   + ",\n"
            "    \"other\": "   + std::to_string(m_other)   + ",\n"
            "    \"total\": "   + std::to_string(m_total)   + ",\n"
            "    \"netTotal\": " + std::to_string(m_total - m_corrected_chars) + ",\n"
            "    \"correctedChars\": " + std::to_string(m_corrected_chars) + ",\n"
            "    \"maxSpeed\": " + std::to_string(m_maxSpeedCPM) + ",\n"
            "    \"maxSpeedChinese\": " + std::to_string(m_maxSpeedCPMCn) + ",\n"
            "    \"maxSpeedNet\": " + std::to_string(m_maxSpeedNet) + ",\n"
            "    \"maxSpeedNetCn\": " + std::to_string(m_maxSpeedNetCn) + ",\n"
            "    \"hourly\": [" + hourly_str + "]\n"
            "  },\n"
            "  \"history\": [\n" + hist_str + "\n  ]\n"
            "}\n";
        m_dirty = false;          // 先在锁内标记已落盘（与 Add/Correct 的 m_dirty 写保持同一锁）
        lk.unlock();              // 释放锁后再做磁盘 I/O：打字线程的 Add 不再阻塞于写盘
        // 原子写：先写 *.tmp 再 rename 覆盖，避免写盘中途崩溃留下半截 JSON 导致下次 Load 失败
        std::filesystem::path tmp = path;
        tmp += L".tmp";
        {
            std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
            if (ofs) {
                ofs.write(json.data(), static_cast<std::streamsize>(json.size()));
                ofs.flush();
            }
        }
        std::error_code ec;
        std::filesystem::rename(tmp, path, ec);  // 失败仅保留 tmp，下次 Flush 重新覆盖
    }

private:
    enum Bucket { kChinese, kEnglish, kDigit, kPunct, kOther };

    struct DayRecord {       // A6：日级历史记录（年/月/周/日聚合由 Phase B/C 据此推导）
        std::string date;            // YYYY-MM-DD
        long long chinese = 0;      // 三序列·汉字
        long long other = 0;        // 三序列·其他（英文+数字+标点+其他）
        long long total = 0;        // 三序列·总
        long long maxSpeed = 0;         // 当日最快·全部字符（毛）
        long long maxSpeedChinese = 0;  // 当日最快·仅汉字（毛）
        long long maxSpeedNet = 0;      // 当日最快·全部字符（净，含纠错惩罚）
        long long maxSpeedNetCn = 0;    // 当日最快·仅汉字（净，含纠错惩罚）
        long long correctedChars = 0;   // 当日累计更正字符数
        long long netTotal = 0;         // 当日净录入字数 = total - correctedChars
    };

    // 解码 wstring 中第 i 个码点（处理 UTF-16 代理对），并把 i 推进到下一单元。
    static unsigned DecodeCodePoint(const std::wstring& s, size_t& i) {
        wchar_t w = s[i];
        if (w >= 0xD800 && w <= 0xDBFF && i + 1 < s.size() &&
            s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
            unsigned cp = 0x10000
                + ((static_cast<unsigned>(w) - 0xD800) << 10)
                + (static_cast<unsigned>(s[i + 1]) - 0xDC00);
            i += 2;
            return cp;
        }
        i += 1;
        return static_cast<unsigned>(w);
    }

    // 按 Unicode 码点分类：汉字 / 英文 / 数字 / 标点（中+英+全角） / 其他。
    static Bucket Classify(unsigned cp) {
        // 汉字：基本 + 扩展A/B/C/D/E/F/G + 兼容表意
        if ((cp >= 0x3400  && cp <= 0x4DBF)   || (cp >= 0x4E00  && cp <= 0x9FFF) ||
            (cp >= 0xF900  && cp <= 0xFAFF)   || (cp >= 0x20000 && cp <= 0x2A6DF) ||
            (cp >= 0x2A700 && cp <= 0x2B73F)  || (cp >= 0x2B740 && cp <= 0x2B81F) ||
            (cp >= 0x2B820 && cp <= 0x2CEAF)  || (cp >= 0x2CEB0 && cp <= 0x2EBEF) ||
            (cp >= 0x30000 && cp <= 0x3134F))
            return kChinese;
        // 英文：A-Z a-z
        if ((cp >= 0x41 && cp <= 0x5A) || (cp >= 0x61 && cp <= 0x7A))
            return kEnglish;
        // 数字：0-9
        if (cp >= 0x30 && cp <= 0x39)
            return kDigit;
        // 标点：英文标点（可见 ascii 非字母数字）+ 中文标点（3000-303F）+ 全角变体（FF00-FFEF）
        if ((cp >= 0x21 && cp <= 0x2F) || (cp >= 0x3A && cp <= 0x40) ||
            (cp >= 0x5B && cp <= 0x60) || (cp >= 0x7B && cp <= 0x7E) ||
            (cp >= 0x3000 && cp <= 0x303F) || (cp >= 0xFF00 && cp <= 0xFFEF))
            return kPunct;
        // 其余（空格、控制符、emoji、符号等）归 other
        return kOther;
    }

    // A5/A7：固定 30s 滑动窗口算 CPM。Add 调 UpdateSpeed 入上屏样本，Correct 入更正样本，
    // 两者都尾随 RecomputeSpeed() 重算当日峰值（毛全部 / 仅汉字 / 净全部 / 净仅汉字）。
    // 窗口长度固定 30s（与落盘间隔一致）：cpm = 等效字数 × 2（30s 为半分钟）。
    // 净当量 = 窗口上屏 - 10 × 窗口更正（中英文不区分，每更正 1 字符 -10 等效字符）；钳 0 防负。
    void UpdateSpeed(int n_all, int n_cn) {
        unsigned long long now = ::GetTickCount64();
        m_recent.push_back({now, n_all, n_cn, 0});
        RecomputeSpeed();
    }

    void RecomputeSpeed() {
        unsigned long long now = ::GetTickCount64();
        unsigned long long cutoff = now - 30000;  // 固定 30s 窗口，丢弃更早样本
        while (!m_recent.empty() && m_recent.front().tick < cutoff)
            m_recent.pop_front();
        long long sum_all = 0, sum_cn = 0, sum_corr = 0;
        for (const auto& s : m_recent) {
            sum_all  += s.all;
            sum_cn   += s.cn;
            sum_corr += s.corr;
        }
        long long gross_all = sum_all * 2;             // 毛·全部字符 CPM
        long long net_all   = sum_all - 10 * sum_corr; // 净当量（钳 0 防负）
        if (net_all < 0) net_all = 0;
        net_all *= 2;                                  // 净·全部字符 CPM
        long long cpm_cn = sum_cn * 2;                // 毛·仅汉字 CPM
        long long net_cn   = sum_cn - 10 * sum_corr;   // 净·仅汉字当量（与净全部共用全局纠错惩罚）
        if (net_cn < 0) net_cn = 0;
        net_cn *= 2;                                   // 净·仅汉字 CPM
        if (gross_all > m_maxSpeedCPM)  m_maxSpeedCPM = gross_all;
        if (net_all   > m_maxSpeedNet)  m_maxSpeedNet = net_all;
        if (cpm_cn    > m_maxSpeedCPMCn) m_maxSpeedCPMCn = cpm_cn;
        if (net_cn    > m_maxSpeedNetCn) m_maxSpeedNetCn = net_cn;
    }

    // A6：跨日归档。比较当前本地日期与 m_today；不同则把当日 current 归档进 history 并清零当日。
    void RolloverIfNeeded() {
        std::string today = TodayStr();
        if (m_today.empty()) { m_today = today; return; }  // 首次：仅记录起始日期，不归档
        if (today == m_today) return;                      // 同一天：不动
        // 跨日：归档当日 → 清零（含 hourly 与速度窗口）
        long long other = m_english + m_digit + m_punct + m_other;  // 三序列之"其他"
        long long net = m_total - m_corrected_chars;
        if (net < 0) net = 0;
        m_history.push_back({ m_today, m_chinese, other, m_total,
                              m_maxSpeedCPM, m_maxSpeedCPMCn,
                              m_maxSpeedNet, m_maxSpeedNetCn, m_corrected_chars, net });
        if (m_history.size() > 400) m_history.erase(m_history.begin());  // 上限，防止无限增长
        m_chinese = m_english = m_digit = m_punct = m_other = m_total = 0;
        m_maxSpeedCPM = m_maxSpeedCPMCn = m_maxSpeedNet = m_maxSpeedNetCn = 0;
        m_corrected_chars = 0;
        for (int h = 0; h < 24; ++h) m_hourly[h] = 0;
        m_recent.clear();
        m_today = today;
        m_dirty = true;
    }

    // A6：当前本地日期 YYYY-MM-DD（与 history/date 字段同格式）
    static std::string TodayStr() {
        SYSTEMTIME st; ::GetLocalTime(&st);
        char buf[16];
        snprintf(buf, sizeof(buf), "%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
        return std::string(buf);
    }

    // —— A3：启动载入，使重启后续算（非致命：文件缺失/解析失败则从头开始）——
    // 仅在 current 对象子串内解析 5 桶，避免未来 history 中同名 key 串扰。
    void Load() {
        std::filesystem::path path = WeaselUserDataPath() / L"weasel_stats.json";
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs) return;
        std::string json;
        std::string line;
        while (std::getline(ifs, line)) json += line;
        if (json.empty()) return;
        const std::string cur = ExtractCurrent(json);
        const std::string& src = cur.empty() ? json : cur;
        m_chinese = ParseInt(src, "chinese");
        m_english = ParseInt(src, "english");
        m_digit   = ParseInt(src, "digit");
        m_punct   = ParseInt(src, "punct");
        m_other   = ParseInt(src, "other");
        m_total   = ParseInt(src, "total");
        m_maxSpeedCPM   = ParseInt(src, "maxSpeed");         // A5：读回当日最快·全部（毛）
        m_maxSpeedCPMCn = ParseInt(src, "maxSpeedChinese");  // A5：读回当日最快·仅汉字（毛）
        m_maxSpeedNet   = ParseInt(src, "maxSpeedNet");      // A7：读回当日最快·净（全字符）
        m_maxSpeedNetCn = ParseInt(src, "maxSpeedNetCn");    // A7：读回当日最快·净（仅汉字）
        m_corrected_chars = ParseInt(src, "correctedChars"); // A7：读回当日累计更正
        ParseHourly(src, m_hourly);  // A4：读回 24 小时桶
        m_today = ExtractString(src, "date");   // A6：读出当日日期，供跨日判断
        if (m_today.empty()) m_today = TodayStr();  // 旧格式无 date：以今日为准，避免误归档
        ParseHistory(json, m_history);             // A6：读回历史日记录
    }

    // 取 current 对象的子串（花括号平衡），隔离 history 中的同名 key。
    static std::string ExtractCurrent(const std::string& json) {
        size_t key = json.find("\"current\"");
        if (key == std::string::npos) return std::string();
        size_t start = json.find('{', key);
        if (start == std::string::npos) return std::string();
        int depth = 0;
        for (size_t i = start; i < json.size(); ++i) {
            if (json[i] == '{') ++depth;
            else if (json[i] == '}') {
                if (--depth == 0) return json.substr(start, i - start + 1);
            }
        }
        return std::string();
    }

    // 在 s 中找 "key" 后第一个非负整数；找不到/解析失败返回 0。
    static long long ParseInt(const std::string& s, const std::string& key) {
        size_t pos = s.find('"' + key + '"');
        if (pos == std::string::npos) return 0;
        pos = s.find_first_of("0123456789", pos + key.size() + 2);
        if (pos == std::string::npos) return 0;
        size_t end = s.find_first_not_of("0123456789", pos);
        try {
            return std::stoll(s.substr(pos, end - pos));
        } catch (...) {
            return 0;
        }
    }

    // 在 s 中找 "key": "value" 形式的字符串值；找不到返回空串。
    static std::string ExtractString(const std::string& s, const std::string& key) {
        size_t pos = s.find('"' + key + '"');
        if (pos == std::string::npos) return std::string();
        size_t q1 = s.find('"', pos + key.size() + 2);  // 值起始引号（跳过 "key" 的闭引号）
        if (q1 == std::string::npos) return std::string();
        size_t q2 = s.find('"', q1 + 1);                // 值结束引号
        if (q2 == std::string::npos) return std::string();
        return s.substr(q1 + 1, q2 - q1 - 1);
    }

    // A6：解析整段 JSON 的 "history":[ {...}, ... ]，逐个对象提取日记录（非致命）。
    static void ParseHistory(const std::string& json, std::vector<DayRecord>& out) {
        size_t pos = json.find("\"history\"");
        if (pos == std::string::npos) return;
        size_t start = json.find('[', pos);
        if (start == std::string::npos) return;
        int depth = 0;       // 仅跟踪 '{'/'}'；history 内无嵌套数组
        size_t objStart = std::string::npos;
        for (size_t i = start + 1; i < json.size(); ++i) {
            char c = json[i];
            if (c == '[') { ++depth; continue; }              // 防御：history 内不应有数组
            if (c == ']') { if (depth == 0) break; --depth; continue; }
            if (c == '{') {
                if (depth == 0 && objStart == std::string::npos) objStart = i;
                ++depth; continue;
            }
            if (c == '}') {
                --depth;
                if (depth == 0 && objStart != std::string::npos) {
                    DayRecord r;
                    std::string obj = json.substr(objStart, i - objStart + 1);
                    r.date = ExtractString(obj, "date");
                    r.chinese = ParseInt(obj, "chinese");
                    r.other = ParseInt(obj, "other");
                    r.total = ParseInt(obj, "total");
                    r.maxSpeed = ParseInt(obj, "maxSpeed");
                    r.maxSpeedChinese = ParseInt(obj, "maxSpeedChinese");
                    r.maxSpeedNet = ParseInt(obj, "maxSpeedNet");
                    r.maxSpeedNetCn = ParseInt(obj, "maxSpeedNetCn");
                    r.correctedChars = ParseInt(obj, "correctedChars");
                    r.netTotal = ParseInt(obj, "netTotal");
                    out.push_back(r);
                    objStart = std::string::npos;
                }
            }
        }
    }

    // 取当前本地小时（0-23），用于时段分布。
    static int CurrentHour() {
        SYSTEMTIME st;
        ::GetLocalTime(&st);
        return st.wHour;
    }

    // 解析 current 内的 "hourly":[...] 数组，填入 hourly[24]（最多 24，缺失补 0）。
    static void ParseHourly(const std::string& s, int hourly[24]) {
        size_t key = s.find("\"hourly\"");
        if (key == std::string::npos) return;
        size_t start = s.find('[', key);
        if (start == std::string::npos) return;
        size_t end = s.find(']', start);
        if (end == std::string::npos) return;
        std::string arr = s.substr(start + 1, end - start - 1);
        int idx = 0;
        size_t pos = 0;
        while (idx < 24 && pos < arr.size()) {
            pos = arr.find_first_of("0123456789", pos);
            if (pos == std::string::npos) break;
            size_t e = arr.find_first_not_of("0123456789", pos);
            try {
                hourly[idx++] = static_cast<int>(std::stoll(arr.substr(pos, e - pos)));
            } catch (...) {
                break;
            }
            pos = (e == std::string::npos) ? e : e + 1;
        }
    }

    WeaselStats() { Load(); }  // 构造即载入已有 JSON，使重启后续算
    WeaselStats(const WeaselStats&) = delete;
    WeaselStats& operator=(const WeaselStats&) = delete;

    long long m_chinese = 0, m_english = 0, m_digit = 0, m_punct = 0, m_other = 0;
    long long m_total = 0;       // = 5 桶之和（严格 汉字+其他=总）
    int m_hourly[24] = {0};      // A4：时段分布，按本地小时累计码点数
    long long m_maxSpeedCPM = 0;    // A5：当日最快速度·全部字符（毛，CPM）
    long long m_maxSpeedCPMCn = 0;  // A5：当日最快速度·仅汉字（毛，CPM）
    long long m_maxSpeedNet = 0;    // A7：当日最快速度·全部字符（净，含纠错惩罚，CPM）
    long long m_maxSpeedNetCn = 0;  // A7：当日最快速度·仅汉字（净，含纠错惩罚，CPM）
    long long m_corrected_chars = 0; // A7：累计更正字符数（净录入字数 = total - 此值）
    struct SpeedSample { unsigned long long tick; int all; int cn; int corr; };  // A5/A7：30s 窗口样本（全部/汉字/更正字符数）
    std::deque<SpeedSample> m_recent;  // A5：固定 30s 滑动窗口样本 (tick_ms, 全部字数, 汉字数)
    std::vector<DayRecord> m_history;  // A6：日级历史（年/月/周聚合由此推导）
    std::string m_today;               // A6：当日日期 YYYY-MM-DD（跨日判断基准）
    std::mutex m_mtx;                  // A6：Add/Flush 跨线程保护 current+history+rollover
    bool m_dirty = false;        // 自上次落盘以来是否有新数据
};
