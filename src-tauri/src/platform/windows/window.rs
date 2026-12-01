//! Window chrome: the caption's colours and icon, the window's shape and its
//! Windows 11 border.
use windows::Win32::{
    Foundation::{HWND, POINT},
    Graphics::{
        Dwm::{
            DwmSetWindowAttribute, DWMWA_BORDER_COLOR, DWMWA_CAPTION_COLOR, DWMWA_COLOR_DEFAULT, DWMWA_COLOR_NONE,
            DWMWA_TEXT_COLOR, DWMWA_USE_IMMERSIVE_DARK_MODE,
        },
        Gdi::{CreatePolygonRgn, SetWindowRgn, WINDING},
    },
    UI::{
        Controls::{SetWindowThemeAttribute, WTA_NONCLIENT, WTA_OPTIONS, WTNCA_NODRAWCAPTION, WTNCA_NODRAWICON},
        WindowsAndMessaging::{
            SetWindowPos, SWP_FRAMECHANGED, SWP_NOACTIVATE, SWP_NOMOVE, SWP_NOSIZE, SWP_NOZORDER,
        },
    },
};

/// Preserve native caption hit testing, snap, system menu and taskbar identity.
/// The caption draws no title or icon; the window still has both.
pub(crate) fn style_main_caption(raw: *mut std::ffi::c_void, rgb: u32) {
    let hwnd = HWND(raw);
    let red = (rgb >> 16) & 255;
    let green = (rgb >> 8) & 255;
    let blue = rgb & 255;
    let color: u32 = red | (green << 8) | (blue << 16); // COLORREF is BGR.
    let dark: i32 = i32::from(red * 299 + green * 587 + blue * 114 < 128_000);
    let text: u32 = if dark != 0 { 0x00e8e8e8 } else { 0x00232323 };
    unsafe {
        // Older Windows versions can reject custom caption colors. Keep their
        // native frame usable and use light/dark appearance where supported.
        for (attribute, value) in [
            (DWMWA_USE_IMMERSIVE_DARK_MODE, dark as u32),
            (DWMWA_CAPTION_COLOR, color),
            (DWMWA_TEXT_COLOR, text),
        ] {
            let _ = DwmSetWindowAttribute(hwnd, attribute, std::ptr::from_ref(&value).cast(), 4);
        }
        // The caption shows neither title nor icon, but the window keeps both:
        // the taskbar, Alt+Tab and screen-share pickers (Discord) name it by them.
        let options = WTA_OPTIONS {
            dwFlags: WTNCA_NODRAWCAPTION | WTNCA_NODRAWICON,
            dwMask: WTNCA_NODRAWCAPTION | WTNCA_NODRAWICON,
        };
        let _ = SetWindowThemeAttribute(
            hwnd,
            WTA_NONCLIENT,
            std::ptr::from_ref(&options).cast(),
            std::mem::size_of::<WTA_OPTIONS>() as u32,
        );
        let _ = SetWindowPos(
            hwnd,
            None,
            0,
            0,
            0,
            0,
            SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE,
        );
    }
}

/// Cuts the window to `points` (window coordinates, physical pixels), or
/// restores the full rectangle when `points` is `None`. Windows owns the
/// region once it is set, so it is not freed here.
pub(crate) fn set_window_region(raw: *mut std::ffi::c_void, points: Option<&[(i32, i32)]>) {
    let hwnd = HWND(raw);
    unsafe {
        match points {
            Some(points) if points.len() >= 3 => {
                let points: Vec<POINT> = points.iter().map(|&(x, y)| POINT { x, y }).collect();
                let region = CreatePolygonRgn(&points, WINDING);
                if !region.is_invalid() {
                    let _ = SetWindowRgn(hwnd, Some(region), true);
                }
            }
            _ => {
                let _ = SetWindowRgn(hwnd, None, true);
            }
        }
    }
}

/// Windows 11 outlines a frameless window's rectangle with a one-pixel
/// border; a shaped window has no rectangle to outline, so it is switched
/// off (`hidden`) or given back. Older Windows ignores the request.
pub(crate) fn hide_window_border(raw: *mut std::ffi::c_void, hidden: bool) {
    let colour: u32 = if hidden { DWMWA_COLOR_NONE } else { DWMWA_COLOR_DEFAULT };
    unsafe {
        let _ = DwmSetWindowAttribute(HWND(raw), DWMWA_BORDER_COLOR, std::ptr::from_ref(&colour).cast(), 4);
    }
}
