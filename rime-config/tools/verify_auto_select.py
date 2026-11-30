# -*- coding: utf-8 -*-
"""离线验证 librime 的「四码唯一自动上屏」行为。

用 output/rime.dll + rime_get_api() 直接跑引擎，绕开 TSF/服务进程。
每输入一键后检查：是否有未读 commit、当前候选数、preedit。
用法: python _probe_auto_select.py [标签]
"""
import ctypes
import os
import pathlib
import sys
from ctypes import c_int, c_char_p, c_void_p, POINTER, Structure, byref

# 仓库根目录：本脚本位于 weasel/rime-config/tools/，上溯三级即 weasel/。
# 可用环境变量 WEASEL_REPO / RIME_USER_DIR 覆盖。
ROOT = pathlib.Path(
    os.environ.get("WEASEL_REPO", pathlib.Path(__file__).resolve().parents[2])
)
DLL = ROOT / "output" / "rime.dll"
SHARED = str(ROOT / "output" / "data")
USER = os.environ.get(
    "RIME_USER_DIR", os.path.join(os.environ.get("APPDATA", ""), "Rime")
)
LOGDIR = str(ROOT / "output" / "_probe_log")
pathlib.Path(LOGDIR).mkdir(parents=True, exist_ok=True)


class RimeTraits(Structure):
    _fields_ = [
        ("data_size", c_int),
        ("shared_data_dir", c_char_p),
        ("user_data_dir", c_char_p),
        ("distribution_name", c_char_p),
        ("distribution_code_name", c_char_p),
        ("distribution_version", c_char_p),
        ("app_name", c_char_p),
        ("modules", POINTER(c_char_p)),
        ("min_log_level", c_int),
        ("log_dir", c_char_p),
        ("prebuilt_data_dir", c_char_p),
        ("staging_dir", c_char_p),
    ]


class RimeCommit(Structure):
    _fields_ = [("data_size", c_int), ("text", c_char_p)]


class RimeComposition(Structure):
    _fields_ = [("length", c_int), ("cursor_pos", c_int),
                ("sel_start", c_int), ("sel_end", c_int),
                ("preedit", c_char_p)]


class RimeCandidate(Structure):
    _fields_ = [("text", c_char_p), ("comment", c_char_p),
                ("reserved", c_void_p)]


class RimeMenu(Structure):
    _fields_ = [("page_size", c_int), ("page_no", c_int),
                ("is_last_page", c_int), ("highlighted_candidate_index", c_int),
                ("num_candidates", c_int), ("candidates", POINTER(RimeCandidate)),
                ("select_keys", c_char_p)]


class RimeContext(Structure):
    _fields_ = [("data_size", c_int), ("composition", RimeComposition),
                ("menu", RimeMenu), ("commit_text_preview", c_char_p),
                ("select_labels", POINTER(c_char_p))]


# RimeApi: int data_size + N 个函数指针（64 位下 data_size 后有 4 字节 padding）
FN = 80
api_slots = (c_void_p * FN)
P_SETUP = ctypes.CFUNCTYPE(None, POINTER(RimeTraits))
P_INIT = ctypes.CFUNCTYPE(None, POINTER(RimeTraits))
P_FINAL = ctypes.CFUNCTYPE(None)
P_CREATE = ctypes.CFUNCTYPE(ctypes.c_size_t)
P_PROCKEY = ctypes.CFUNCTYPE(c_int, ctypes.c_size_t, c_int, c_int)
P_GETCOMMIT = ctypes.CFUNCTYPE(c_int, ctypes.c_size_t, POINTER(RimeCommit))
P_FREECOMMIT = ctypes.CFUNCTYPE(c_int, POINTER(RimeCommit))
P_GETCTX = ctypes.CFUNCTYPE(c_int, ctypes.c_size_t, POINTER(RimeContext))
P_FREECTX = ctypes.CFUNCTYPE(c_int, POINTER(RimeContext))
P_SELECT = ctypes.CFUNCTYPE(c_int, ctypes.c_size_t, c_char_p)
P_DESTROY = ctypes.CFUNCTYPE(c_int, ctypes.c_size_t)
P_CLEAR = ctypes.CFUNCTYPE(None, ctypes.c_size_t)


def s(b):
    return b.decode("utf-8", "replace") if b else ""


def main():
    label = sys.argv[1] if len(sys.argv) > 1 else "未标注"
    rime = ctypes.CDLL(str(DLL))
    rime.rime_get_api.restype = c_void_p
    addr = rime.rime_get_api()
    if not addr:
        print("!! rime_get_api 返回空")
        return 2
    # 跳过 data_size(int) + padding
    slots = api_slots.from_address(addr + 8)

    def fn(idx, proto):
        p = slots[idx]
        if not p:
            raise RuntimeError("RimeApi 槽位 %d 为空" % idx)
        return ctypes.cast(c_void_p(p), proto)

    # 槽位顺序依据 librime/src/rime_api.h 的 RimeApi 定义
    setup = fn(0, P_SETUP)
    initialize = fn(2, P_INIT)
    finalize = fn(3, P_FINAL)
    create_session = fn(13, P_CREATE)
    find_session = fn(14, ctypes.CFUNCTYPE(c_int, ctypes.c_size_t))
    destroy_session = fn(15, P_DESTROY)
    process_key = fn(18, P_PROCKEY)
    clear_composition = fn(20, P_CLEAR)
    get_commit = fn(21, P_GETCOMMIT)
    free_commit = fn(22, P_FREECOMMIT)
    get_context = fn(23, P_GETCTX)
    free_context = fn(24, P_FREECTX)
    select_schema = fn(34, P_SELECT)

    traits = RimeTraits()
    traits.data_size = ctypes.sizeof(RimeTraits) - ctypes.sizeof(c_int)
    traits.shared_data_dir = SHARED.encode()
    traits.user_data_dir = USER.encode()
    traits.distribution_name = b"Rime"
    traits.distribution_code_name = b"Weasel"
    traits.distribution_version = b"0.17.4"
    traits.app_name = b"rime.auto_select_probe"
    traits.min_log_level = 2
    traits.log_dir = LOGDIR.encode()
    setup(byref(traits))
    initialize(None)

    sid = create_session()
    ok = select_schema(sid, b"xiaohe_yinxing")
    print("=== 标签: %s ===" % label)
    print("session=%d  select_schema=%s" % (sid, bool(ok)))

    # 从码表里自动挑 4 个「4 码且该编码只有一个词条」的用例
    cases = []
    dict_path = pathlib.Path(USER) / "xiaohe_yinxing.dict.yaml"
    import collections
    by_code = collections.defaultdict(list)
    for line in dict_path.read_text(encoding="utf-8-sig").splitlines():
        parts = line.split("\t")
        if len(parts) >= 2 and len(parts[1]) == 4 and parts[1].isalpha():
            by_code[parts[1]].append(parts[0])
    for code, words in by_code.items():
        if len(words) == 1 and len(cases) < 4:
            cases.append((code, words[0]))
    # 固定补一个「真重码」对照：anui 在码表里有 2 个词条，应保留候选窗
    cases = [("anui", "/".join(by_code["anui"]))] + [c for c in cases if c[0] != "anui"][:3]

    for code, expect in cases:
        clear_composition(sid)
        # 清掉可能残留的 commit
        drain = RimeCommit()
        drain.data_size = ctypes.sizeof(RimeCommit) - ctypes.sizeof(c_int)
        while get_commit(sid, byref(drain)):
            free_commit(byref(drain))
        steps = []
        for i, ch in enumerate(code, 1):
            process_key(sid, ord(ch), 0)
            commit = RimeCommit()
            commit.data_size = ctypes.sizeof(RimeCommit) - ctypes.sizeof(c_int)
            text = ""
            if get_commit(sid, byref(commit)):
                text = s(commit.text)
                free_commit(byref(commit))
            ctx = RimeContext()
            ctx.data_size = ctypes.sizeof(RimeContext) - ctypes.sizeof(c_int)
            ncand, preedit = -1, ""
            if get_context(sid, byref(ctx)):
                ncand = ctx.menu.num_candidates
                preedit = s(ctx.composition.preedit)
                free_context(byref(ctx))
            steps.append((i, text, ncand, preedit))
        print("  编码 %-6s 期望 %-8s" % (code, expect))
        for i, text, ncand, preedit in steps:
            mark = "  <== 自动上屏" if text else ""
            print("    第%d键  commit=%-10r 候选数=%-3s preedit=%-10r%s"
                  % (i, text, ncand, preedit, mark))
        final_commit = "".join(t for _, t, _, _ in steps if t)
        print("    => 4码内上屏文本: %r  %s"
              % (final_commit, "YES" if final_commit else "NO"))

    # 抽样统计：随机取 150 个「4 码且码表唯一」的编码，量化自动上屏率
    import random
    pool = [k for k, v in by_code.items() if len(v) == 1]
    random.seed(20261130)
    sample = random.sample(pool, min(1000, len(pool)))
    auto, blocked_by_menu = 0, 0
    for code in sample:
        clear_composition(sid)
        drain = RimeCommit()
        drain.data_size = ctypes.sizeof(RimeCommit) - ctypes.sizeof(c_int)
        while get_commit(sid, byref(drain)):
            free_commit(byref(drain))
        for ch in code:
            process_key(sid, ord(ch), 0)
        commit = RimeCommit()
        commit.data_size = ctypes.sizeof(RimeCommit) - ctypes.sizeof(c_int)
        text = ""
        if get_commit(sid, byref(commit)):
            text = s(commit.text)
            free_commit(byref(commit))
        if text:
            auto += 1
        else:
            ctx = RimeContext()
            ctx.data_size = ctypes.sizeof(RimeContext) - ctypes.sizeof(c_int)
            if get_context(sid, byref(ctx)):
                if ctx.menu.num_candidates > 1:
                    blocked_by_menu += 1
                free_context(byref(ctx))
    print("  抽样 %d 个 4码唯一编码: 自动上屏 %d (%.1f%%), 未上屏 %d (其中多候选重码 %d)"
          % (len(sample), auto, 100.0 * auto / len(sample),
             len(sample) - auto, blocked_by_menu))

    # 连续输入：自动上屏后能否马上开始下一组编码
    clear_composition(sid)
    drain = RimeCommit()
    drain.data_size = ctypes.sizeof(RimeCommit) - ctypes.sizeof(c_int)
    while get_commit(sid, byref(drain)):
        free_commit(byref(drain))
    collected = []
    for ch in "zzzz" + "zzzu":
        process_key(sid, ord(ch), 0)
        commit = RimeCommit()
        commit.data_size = ctypes.sizeof(RimeCommit) - ctypes.sizeof(c_int)
        if get_commit(sid, byref(commit)):
            collected.append(s(commit.text))
            free_commit(byref(commit))
    print("  连续输入 zzzz+zzzu -> %r (期望 ['走走','自作自受'])"
          % collected)

    destroy_session(sid)
    finalize()
    return 0


if __name__ == "__main__":
    sys.exit(main())
