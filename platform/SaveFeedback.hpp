#pragma once
#include "cliptiq/editor.hpp"
#include "cliptiq/locale.hpp"
#include <chrono>

namespace cliptiq {
// Keep rapid edits in one visual transition. This never delays a write or a
// command waiting for it, and a failed write cancels any pending checkmark.
struct SaveFeedback {
  using Clock = std::chrono::steady_clock;
  enum class Phase { Idle, Saving, Saved, Failed };
  enum class Event { Change, Completed, Selection };
  Phase phase = Phase::Idle;
  Clock::time_point confirm_after{};
  std::string error;

  bool update(const Result<void>& result, const SnippetEditorSession& model,
              Event event, Clock::time_point now = Clock::now()) {
    auto previous = phase;
    if (!result) {
      error = tr(result.error().message);
      phase = Phase::Failed;
      return true;
    }
    if (event == Event::Selection) {
      phase = Phase::Idle;
    } else {
      if (event == Event::Change)
        confirm_after = now + std::chrono::milliseconds(450);
      phase = model.saving() || now < confirm_after ? Phase::Saving
            : model.has_unsaved() ? Phase::Failed : Phase::Saved;
    }
    error.clear();
    return phase != previous;
  }

  bool tick(const SnippetEditorSession& model, Clock::time_point now = Clock::now()) {
    if (phase != Phase::Saving || model.saving() || now < confirm_after) return false;
    return update({}, model, Event::Completed, now);
  }

  std::string label() const {
    switch (phase) {
      case Phase::Saving: return tr("Saving locally...");
      case Phase::Saved: return u8"\u2713  " + tr("Saved locally.");
      case Phase::Failed: return error.empty() ? tr("Changes not saved.") : error;
      default: return tr("Changes save locally. Undo history resets when you change the selected item.");
    }
  }
};
} // namespace cliptiq
