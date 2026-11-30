#pragma once

#include <GfxRenderer.h>

#include <string>

#include "activities/Activity.h"

class StickySystemMenuActivity final : public Activity {
 public:
  explicit StickySystemMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isSystemMenuActivity() const override { return true; }

 private:
  int selectedIndex = 2;  // Highlight current system (ota_2)
  int queuedNotesCount = 0;
  GfxRenderer::Orientation prevOrientation = GfxRenderer::Portrait;
  std::string statusMsg;
  bool menuLayoutReady = false;
  bool autoFlushChecked = false;
  int cardX = 36;
  int cardY = 156;
  int cardW = 408;
  int cardH = 500;
  int listTop = 255;
  int rowStep = 78;
  int rowH = 64;
  unsigned long openedAtMs = 0;

  void executeSelection(int idx);
  void triggerQueueFlush();
  void openWebStudio();
};
