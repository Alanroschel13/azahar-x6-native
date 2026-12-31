// Copyright 2016-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <array>
#include <cmath>

#include "common/math_util.h"
#include "common/settings.h"

namespace Layout {

/// Orientation of the 3DS displays
enum class DisplayOrientation {
    Landscape,        // Default orientation of the 3DS
    Portrait,         // 3DS rotated 90 degrees counter-clockwise
    LandscapeFlipped, // 3DS rotated 180 degrees counter-clockwise
    PortraitFlipped,  // 3DS rotated 270 degrees counter-clockwise
};

/// Describes the horizontal coordinates for the right eye screen when using Cardboard VR
struct CardboardSettings {
    u32 top_screen_right_eye;
    u32 bottom_screen_right_eye;
    s32 user_x_shift;
};

/// Describes the layout of the window framebuffer (size and top/bottom screen positions)
struct FramebufferLayout {
    u32 width;
    u32 height;
    bool top_screen_enabled;
    bool bottom_screen_enabled;
    Common::Rectangle<u32> top_screen;
    Common::Rectangle<u32> bottom_screen;
    // is_rotated is true when the screen is in landscape mode - not sure why!
    bool is_rotated = true;
    bool additional_screen_enabled = false;
    // top_opacity is currently not used but could be used in the future
    float top_opacity = 1.0f;
    float bottom_opacity = 1.0f;
    /// Cashew 3DS: parte da tela de baixo mostrada no painel (frações; o toque é mapeado de volta)
    Common::Rectangle<float> bottom_crop{0.0f, 0.0f, 1.0f, 1.0f};
    /// Cashew 3DS: botões recortados da tela de baixo e postos sobre a de cima (batalha integrada).
    /// dst: onde aparece; src: a parte da tela de baixo (frações). O toque num deles vai para src.
    struct CashewWidget {
        Common::Rectangle<u32> dst;
        Common::Rectangle<float> src;
        bool capsule = false;
        float mask_cx = 0, mask_cy = 0, mask_rx = 0, mask_ry = 0; ///< elipse do botão (frações da tela de baixo)
        /// Ponto da tela de baixo (frações) que recebe o toque; negativo = centro da máscara (mask_cx, mask_cy).
        float touch_x = -1, touch_y = -1;
        /// Elipse da máscara fora do centro do recorte (círculo cortado pela borda): o toque segue a elipse real.
        bool exact_mask = false;

        bool Contains(u32 x, u32 y) const {
            if (x < dst.left || x >= dst.right || y < dst.top || y >= dst.bottom)
                return false;
            if (exact_mask && mask_rx > 0 && mask_ry > 0) {
                const float u = src.left + (x - dst.left + 0.5f) / dst.GetWidth() * (src.right - src.left);
                const float v = src.top + (y - dst.top + 0.5f) / dst.GetHeight() * (src.bottom - src.top);
                const float ex = (u - mask_cx) / mask_rx, ey = (v - mask_cy) / mask_ry;
                return ex * ex + ey * ey <= 1.f;
            }
            float dx = std::abs(2.f * (x - dst.left) / dst.GetWidth() - 1.f);
            const float dy = 2.f * (y - dst.top) / dst.GetHeight() - 1.f;
            if (capsule)
                dx = std::max(0.f, (dx - 0.64f) / 0.36f);
            return dx * dx + dy * dy <= 1.f;
        }
    };
    std::array<CashewWidget, 8> cashew_widgets{};
    u32 cashew_widget_count = 0;
    u32 cashew_version = 0;
    bool additional_screen_is_bottom = false;
    Common::Rectangle<u32> additional_screen;
    CardboardSettings cardboard;

    /**
     * Returns the ratio of pixel size of the top screen, compared to the native size of the 3DS
     * screen.
     */
    u32 GetScalingRatio() const;

    /**
     * Check if the given x/y coordinates are within the touchpad specified by the framebuffer
     * layout
     * @param framebuffer_x Framebuffer x-coordinate to check
     * @param framebuffer_y Framebuffer y-coordinate to check
     * @return True if the coordinates are within the touchpad, otherwise false
     */
    bool IsWithinTouchscreen(unsigned framebuffer_x, unsigned framebuffer_y) const;

    static float GetAspectRatioValue(Settings::AspectRatio aspect_ratio);

    Settings::StereoRenderOption render_3d_mode = Settings::values.render_3d.GetValue();
};

/**
 * Method to create a rotated copy of a framebuffer layout, used to rotate to upright mode
 */
FramebufferLayout reverseLayout(FramebufferLayout layout);

/**
 * Factory method for constructing a default FramebufferLayout with screens on top of one another
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_swapped if true, the bottom screen will be displayed above the top screen
 * @param upright if true, the screens will be rotated 90 degrees anti-clockwise
 * @return Newly created FramebufferLayout object with default screen regions initialized
 */
FramebufferLayout DefaultFrameLayout(u32 width, u32 height, bool is_swapped, bool upright);

/**
 * Factory method for constructing the mobile Full Width (Default) layout
 * Two screens at top, full width (so different heights)
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_swapped if true, the bottom screen will be displayed above the top screen
 * @return Newly created FramebufferLayout object with mobile portrait screen regions initialized
 */
FramebufferLayout PortraitTopFullFrameLayout(u32 width, u32 height, bool is_swapped,
                                             bool upright = false);

/**
 * Factory method for constructing the mobile Original layout
 * Two screens at top, equal heights
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_swapped if true, the bottom screen will be displayed above the top screen
 * @return Newly created FramebufferLayout object with mobile portrait screen regions initialized
 */
FramebufferLayout PortraitOriginalLayout(u32 width, u32 height, bool is_swapped,
                                         bool upright = false);

/**
 * Factory method for constructing a FramebufferLayout with only the top or bottom screen
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_swapped if true, the bottom screen will be displayed (and the top won't be displayed)
 * @param upright if true, the screens will be rotated 90 degrees anti-clockwise
 * @return Newly created FramebufferLayout object with default screen regions initialized
 */
FramebufferLayout SingleFrameLayout(u32 width, u32 height, bool is_swapped, bool upright);

/**
 * Factory method for constructing a Frame with differently sized top and bottom windows
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_swapped if true, the bottom screen will be the large display
 * @param upright if true, the screens will be rotated 90 degrees anti-clockwise
 * @param scale_factor The ratio between the large screen with respect to the smaller screen
 * @param vertical_alignment The vertical alignment of the smaller screen relative to the larger
 * screen
 * @return Newly created FramebufferLayout object with default screen regions initialized
 */
FramebufferLayout LargeFrameLayout(u32 width, u32 height, bool is_swapped, bool upright,
                                   float scale_factor,
                                   Settings::SmallScreenPosition small_screen_position);
/**
 * Factory method for constructing a frame with 2.5 times bigger top screen on the right,
 * and 1x top and bottom screen on the left
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_swapped if true, the bottom screen will be the large display
 * @param upright if true, the screens will be rotated 90 degrees anti-clockwise
 * @param scale_factor determines the proportion of large to small. Must be >= 1
 * @param small_screen_position determines where the small screen appears relative to the large
 * screen
 * @return Newly created FramebufferLayout object with default screen regions initialized
 */
FramebufferLayout HybridScreenLayout(u32 width, u32 height, bool swapped, bool upright);

/**
 * Factory method for constructing a Frame with the Top screen and bottom
 * screen on separate windows
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_secondary if true, the bottom screen will be enabled instead of the top screen
 * @return Newly created FramebufferLayout object with default screen regions initialized
 */
FramebufferLayout SeparateWindowsLayout(u32 width, u32 height, bool is_secondary, bool upright);

/**
 * Method for constructing the secondary layout for Android, based on
 * the appropriate setting.
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 */
FramebufferLayout AndroidSecondaryLayout(u32 width, u32 height);

/**
 * Factory method for constructing a custom FramebufferLayout
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @return Newly created FramebufferLayout object with default screen regions initialized
 */
FramebufferLayout CustomFrameLayout(u32 width, u32 height, bool is_swapped,
                                    bool is_portrait_mode = false);

/**
 * Convenience method to get frame layout by resolution scale
 * Read from the current settings to determine which layout to use.
 * @param res_scale resolution scale factor
 * @param is_portrait_mode defaults to false
 */
FramebufferLayout FrameLayoutFromResolutionScale(u32 res_scale, bool is_secondary = false,
                                                 bool is_portrait_mode = false);

/**
 * Convenience method for transforming a frame layout when using Cardboard VR
 * @param layout frame layout to transform
 * @return layout transformed with the user cardboard settings
 */
FramebufferLayout GetCardboardSettings(const FramebufferLayout& layout);

std::pair<unsigned, unsigned> GetMinimumSizeFromLayout(Settings::LayoutOption layout,
                                                       bool upright_screen);

std::pair<unsigned, unsigned> GetMinimumSizeFromPortraitLayout();

} // namespace Layout
