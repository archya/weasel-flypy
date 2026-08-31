#include "stdafx.h"
#include "WeaselTSF.h"
#include "CandidateList.h"
#include "ResponseParser.h"

STDMETHODIMP WeaselTSF::DoEditSession(TfEditCookie ec) {
  // get commit string from server
  std::wstring commit;
  weasel::Config config;
  auto context = std::make_shared<weasel::Context>();
  weasel::ResponseParser parser(&commit, context.get(), &_status, &config,
                                &_cand->style());

  bool ok = m_client.GetResponseData(std::ref(parser));

  _UpdateLanguageBar(_status);

  bool compositionEnded = false;
  if (ok) {
    compositionEnded = false;
    if (!commit.empty()) {
      // For auto-selecting, commit and preedit can both exist.
      // Commit the old TSF composition. If Rime immediately has a new
      // preedit (top-word input), _EndComposition() drops the local pointer
      // synchronously, so the following state check starts a new TSF
      // composition instead of observing the old one.
      if (!_IsComposing()) {
        _fCompPosPlaced = FALSE;  // a fresh composition starts unseeded
        _StartComposition(_pEditSessionContext,
                          _fCUASWorkaroundEnabled && !config.inline_preedit);
        // StartUI() has recreated the window by now; re-apply the remembered
        // position, which was dropped earlier while no window existed.
        _ApplyPendingPosition();
      }
      _InsertText(_pEditSessionContext, commit);
      // Keep the candidate UI alive while the replacement composition is
      // being created; otherwise the key-down path destroys the old window
      // and the new one cannot be positioned until key-up.
      _EndComposition(_pEditSessionContext, false, !_status.composing);
      compositionEnded = true;
      _committed = TRUE;
    } else {
      _committed = FALSE;
    }
    if (_status.composing && (compositionEnded || !_IsComposing())) {
      // Capture the pre-composition caret SYNCHRONOUSLY, here, before
      // _StartComposition queues an async session (by which point LibreOffice
      // has already degenerated the selection into a zero-height composition
      // point). This is the earliest moment the caret rect is still valid.
      {
        _fCompPosPlaced = FALSE;  // a fresh composition starts unseeded
        com_ptr<ITfContextView> pView;
        RECT rc2 = {0};
        BOOL f2 = FALSE;
        TF_SELECTION sel2 = {0};
        ULONG n2 = 0;
        if (_pEditSessionContext->GetActiveView(&pView) == S_OK &&
            _pEditSessionContext->GetSelection(ec, TF_DEFAULT_SELECTION, 1,
                                               &sel2, &n2) == S_OK) {
          pView->GetTextExt(ec, sel2.range, &rc2, &f2);
          sel2.range->Release();
          // Seed immediately (sync) so _UpdateUI below shows at the new spot.
          if (rc2.top != rc2.bottom && (rc2.left != 0 || rc2.top != 0))
            _SetCompositionPosition(rc2);
        }
      }
      _StartComposition(_pEditSessionContext,
                        _fCUASWorkaroundEnabled && !config.inline_preedit);
      // The seed above ran before StartUI() recreated the candidate window, so
      // weasel::UI::UpdateInputPosition() dropped it (it no-ops while no window
      // exists). Re-apply the remembered rect now that the window is there.
      _ApplyPendingPosition();
    } else if (!_status.composing && _IsComposing()) {
      _EndComposition(_pEditSessionContext, true);
    }
    if (_IsComposing() && config.inline_preedit) {
      _ShowInlinePreedit(_pEditSessionContext, context);
    }
  }

  if (ok && !compositionEnded)
    _UpdateCompositionWindow(_pEditSessionContext);
  // Keep the existing candidate window alive during top-word input, but
  // publish the new candidates in this key-down edit session. Positioning is
  // still updated by the queued read session after the new composition is
  // created.
  _UpdateUI(*context, _status);

  // Keep the last valid caret rect current so the first composition of a
  // session (whose GetTextExt degenerates on CUAS hosts) can be seeded.
  if (!_status.composing)
    _CacheCaretRect(ec, _pEditSessionContext);

  return TRUE;
}
