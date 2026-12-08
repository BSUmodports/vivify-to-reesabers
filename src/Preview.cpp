#include "VTR/Preview.hpp"

#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>

#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/Rect.hpp"
#include "UnityEngine/Sprite.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/TextureFormat.hpp"
#include "UnityEngine/Vector2.hpp"
#include "VTR/Common.hpp"
#include "VTR/DebugLog.hpp"
#include "VTR/Trace.hpp"
#include "bsml/shared/BSML/MainThreadScheduler.hpp"
#include "vtr/Render.hpp"

namespace VTR::Preview {

namespace {

constexpr int kSize = 192;
constexpr float kDegreesPerSecond = 20.0f;  // "slowly"
constexpr double kFrameSeconds = 1.0 / 15.0;

using Clock = std::chrono::steady_clock;

// UnityW: true only while the image is still alive in Unity. A raw pointer
// outlived the panel when Unity destroyed it, and the next frame's set_sprite
// on the dead object threw an il2cpp exception that took the game down.
UnityW<HMUI::ImageView> gImage;
SafePtrUnity<UnityEngine::Texture2D> gTexture;
SafePtrUnity<UnityEngine::Sprite> gSprite;
std::shared_ptr<std::vector<vtr::PreviewModel> const> gModels;
bool gVisible = false;
bool gTicking = false;
int gGeneration = 0;
float gYaw = 0;
Clock::time_point gLastFrame;

std::mutex gMutex;  // guards gPending
std::vector<uint8_t> gPending;
int gPendingGeneration = -1;
std::atomic<bool> gRendering{false};
bool gBroken = false;       // a preview step failed: no preview for the rest of the session
int gTracedGeneration = -1;  // first upload of a result is recorded for crash recovery

void Disable(char const* what) {
  gBroken = true;
  gTicking = false;
  gModels.reset();
  Log.error("preview disabled for this session: {}", what);
  DebugLog::Line("preview", std::string("disabled for this session: ") + what);
  try {
    if (gImage) gImage->get_gameObject()->SetActive(false);
  } catch (...) {
  }
}

void EnsureTexture() {
  if (gTexture && gSprite) return;
  auto* tex = UnityEngine::Texture2D::New_ctor(kSize, kSize, UnityEngine::TextureFormat::RGBA32, false);
  // Keep Unity's asset cleanup (song start, menu changes) from destroying them.
  tex->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  gTexture = tex;
  auto sprite = UnityEngine::Sprite::Create(tex, UnityEngine::Rect(0, 0, kSize, kSize), UnityEngine::Vector2(0.5f, 0.5f),
                                            100.0f);
  if (sprite) sprite->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  gSprite = sprite.unsafePtr();
}

void Upload(std::vector<uint8_t> const& rgba) {
  if (rgba.size() != static_cast<size_t>(kSize) * kSize * 4) return;  // LoadRawTextureData throws on a size mismatch
  EnsureTexture();
  if (!gTexture || !gSprite) return;
  auto data = ArrayW<uint8_t>(static_cast<il2cpp_array_size_t>(rgba.size()));
  std::memcpy(data.begin(), rgba.data(), rgba.size());
  gTexture->LoadRawTextureData(data);
  gTexture->Apply();
  if (gImage) {
    gImage->set_sprite(gSprite.ptr());
    gImage->get_gameObject()->SetActive(true);
  }
}

void Tick() {
  if (gBroken || !gVisible || !gModels) {
    gTicking = false;
    return;
  }
  try {
    {
      std::lock_guard lock(gMutex);
      if (gPendingGeneration == gGeneration && !gPending.empty()) {
        // The first frame of each result is traced, so a crash here turns the
        // preview off on the next launch (Controller::RecoverFromPreviousCrash).
        bool const first = gTracedGeneration != gGeneration;
        if (first) {
          Trace::Begin("preview");
          Trace::Step("preview first frame");
        }
        Upload(gPending);
        gPending.clear();
        if (first) {
          gTracedGeneration = gGeneration;
          Trace::End();
        }
      }
    }
    auto now = Clock::now();
    double dt = std::chrono::duration<double>(now - gLastFrame).count();
    if (dt >= kFrameSeconds && !gRendering.exchange(true)) {
      gLastFrame = now;
      gYaw = std::fmod(gYaw + kDegreesPerSecond * static_cast<float>(std::min(dt, 0.25)), 360.0f);
      auto models = gModels;
      int generation = gGeneration;
      float yaw = gYaw;
      std::thread([models, generation, yaw]() {
        vtr::render::View view;
        view.size = kSize;
        view.yawDegrees = yaw;
        view.maxTriangles = 40000;
        std::vector<uint8_t> img;
        try {
          img = vtr::render::Draw(*models, view);
        } catch (...) {
          img.clear();
        }
        {
          std::lock_guard lock(gMutex);
          gPending = std::move(img);
          gPendingGeneration = generation;
        }
        gRendering = false;
      }).detach();
    }
  } catch (std::exception const& e) {
    Disable(e.what());
    return;
  } catch (...) {
    // il2cpp exceptions (a destroyed Unity object) are not std::exceptions.
    Disable("Unity error");
    return;
  }
  BSML::MainThreadScheduler::Schedule(Tick);
}

void StartTicking() {
  if (gBroken || gTicking || !gVisible || !gModels) return;
  gTicking = true;
  gLastFrame = Clock::now() - std::chrono::seconds(1);
  BSML::MainThreadScheduler::Schedule(Tick);
}

}  // namespace

void Attach(HMUI::ImageView* image) {
  gImage = image;
  try {
    if (gImage) gImage->get_gameObject()->SetActive(false);
  } catch (...) {
  }
}

void Show(std::vector<vtr::PreviewModel> const& models) {
  gGeneration++;
  if (gBroken || models.empty()) {
    Clear();
    return;
  }
  gModels = std::make_shared<std::vector<vtr::PreviewModel> const>(models);
  StartTicking();
}

void Clear() {
  gGeneration++;
  gModels.reset();
  try {
    if (gImage) gImage->get_gameObject()->SetActive(false);
  } catch (...) {
  }
}

void SetVisible(bool visible) {
  gVisible = visible;
  if (visible) StartTicking();
}

}  // namespace VTR::Preview
