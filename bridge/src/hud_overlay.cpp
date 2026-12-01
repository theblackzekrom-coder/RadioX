#include "hud_overlay.h"

#include "guard.h"
#include "log_file.h"

#include <Windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "gdi32.lib")

namespace bridge::hud {

namespace {

using Microsoft::WRL::ComPtr;

void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) {
        char message[96];
        std::snprintf(message, sizeof(message), "%s failed 0x%08lX", what,
                      static_cast<unsigned long>(hr));
        throw std::runtime_error(message);
    }
}

std::wstring widen(const std::string& text) {
    if (text.empty()) return {};
    const int size = ::MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (size <= 0) return {};
    std::wstring out(static_cast<size_t>(size), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(),
                          size);
    // Line breaks in a title would push the second line out of the strip.
    std::replace_if(out.begin(), out.end(), [](wchar_t c) { return c < 32; }, L' ');
    return out;
}

D2D1_COLOR_F colour(uint32_t rgb, float alpha = 1.0f) {
    return D2D1::ColorF(((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f,
                        (rgb & 255) / 255.0f, alpha);
}

// Counts glyph 0, the "missing character" box, in a laid-out line.
class GlyphCounter final : public IDWriteTextRenderer {
public:
    size_t missing = 0;

    HRESULT __stdcall QueryInterface(REFIID id, void** out) override {
        if (id == __uuidof(IUnknown) || id == __uuidof(IDWritePixelSnapping) ||
            id == __uuidof(IDWriteTextRenderer)) {
            *out = this;
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG __stdcall AddRef() override { return 1; }  // lives on the stack
    ULONG __stdcall Release() override { return 1; }
    HRESULT __stdcall IsPixelSnappingDisabled(void*, BOOL* out) override {
        *out = FALSE;
        return S_OK;
    }
    HRESULT __stdcall GetCurrentTransform(void*, DWRITE_MATRIX* out) override {
        *out = {1, 0, 0, 1, 0, 0};
        return S_OK;
    }
    HRESULT __stdcall GetPixelsPerDip(void*, FLOAT* out) override {
        *out = 1;
        return S_OK;
    }
    HRESULT __stdcall DrawGlyphRun(void*, FLOAT, FLOAT, DWRITE_MEASURING_MODE,
                                   const DWRITE_GLYPH_RUN* run,
                                   const DWRITE_GLYPH_RUN_DESCRIPTION*, IUnknown*) override {
        for (UINT32 i = 0; i < run->glyphCount; ++i) missing += run->glyphIndices[i] == 0;
        return S_OK;
    }
    HRESULT __stdcall DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*,
                                    IUnknown*) override {
        return S_OK;
    }
    HRESULT __stdcall DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*,
                                        IUnknown*) override {
        return S_OK;
    }
    HRESULT __stdcall DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL,
                                       IUnknown*) override {
        return S_OK;
    }
};

}  // namespace

struct Renderer::Impl {
    bool com = false;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> write;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID2D1DCRenderTarget> target;
    ComPtr<IDWriteTextFormat> title_format, artist_format;
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ previous = nullptr;
    uint32_t* bits = nullptr;
    int width = 0, height = 0;
    std::string art_key;
    ComPtr<ID2D1Bitmap> art;

    void release_bitmap() {
        if (dc && previous) ::SelectObject(dc, previous);
        if (bitmap) ::DeleteObject(bitmap);
        bitmap = nullptr;
        previous = nullptr;
        bits = nullptr;
        width = height = 0;
    }

    void resize(int w, int h) {
        if (w == width && h == height) return;
        release_bitmap();
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = w;
        info.bmiHeader.biHeight = -h;  // top down
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* memory = nullptr;
        bitmap = ::CreateDIBSection(dc, &info, DIB_RGB_COLORS, &memory, nullptr, 0);
        if (!bitmap) throw std::runtime_error("CreateDIBSection failed");
        previous = ::SelectObject(dc, bitmap);
        bits = static_cast<uint32_t*>(memory);
        width = w;
        height = h;
    }

    ComPtr<IDWriteTextFormat> format(float size, DWRITE_FONT_WEIGHT weight) {
        ComPtr<IDWriteTextFormat> out;
        // Windows' condensed face, slanted like the game's headings. Other
        // scripts and emoji come from font fallback.
        check(write->CreateTextFormat(L"Bahnschrift", nullptr, weight,
                                      DWRITE_FONT_STYLE_OBLIQUE,
                                      DWRITE_FONT_STRETCH_SEMI_CONDENSED, size, L"", &out),
              "CreateTextFormat");
        out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        ComPtr<IDWriteInlineObject> ellipsis;
        check(write->CreateEllipsisTrimmingSign(out.Get(), &ellipsis), "ellipsis");
        const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        check(out->SetTrimming(&trimming, ellipsis.Get()), "SetTrimming");
        return out;
    }

    // Keeps the last good picture when a new one cannot be decoded.
    void load_art(const Frame& frame) {
        if (frame.art_key == art_key) return;
        art_key = frame.art_key;
        art.Reset();
        if (frame.art.empty() || !wic) return;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> first;
        ComPtr<IWICFormatConverter> converter;
        if (FAILED(wic->CreateStream(&stream)) ||
            FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(frame.art.data()),
                                                static_cast<DWORD>(frame.art.size()))) ||
            FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr,
                                                WICDecodeMetadataCacheOnDemand, &decoder)) ||
            FAILED(decoder->GetFrame(0, &first))) {
            return;
        }
        UINT w = 0, h = 0;
        if (FAILED(first->GetSize(&w, &h)) || !w || !h || w > 4096 || h > 4096 ||
            FAILED(wic->CreateFormatConverter(&converter)) ||
            FAILED(converter->Initialize(first.Get(), GUID_WICPixelFormat32bppPBGRA,
                                         WICBitmapDitherTypeNone, nullptr, 0,
                                         WICBitmapPaletteTypeCustom))) {
            return;
        }
        target->CreateBitmapFromWicBitmap(converter.Get(), nullptr, &art);
    }
};

Renderer::Renderer() : impl_(std::make_unique<Impl>()) {
    Impl& i = *impl_;
    i.com = SUCCEEDED(::CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    check(::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, i.d2d.GetAddressOf()),
          "D2D1CreateFactory");
    check(::DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                reinterpret_cast<IUnknown**>(i.write.GetAddressOf())),
          "DWriteCreateFactory");
    // Without WIC there is simply no album art.
    ::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                       IID_PPV_ARGS(&i.wic));
    // Software drawing: the HUD never touches the graphics card the game uses.
    const D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    check(i.d2d->CreateDCRenderTarget(&properties, &i.target), "CreateDCRenderTarget");
    i.dc = ::CreateCompatibleDC(nullptr);
    if (!i.dc) throw std::runtime_error("CreateCompatibleDC failed");
    i.title_format = i.format(19.0f, DWRITE_FONT_WEIGHT_BOLD);
    i.artist_format = i.format(13.0f, DWRITE_FONT_WEIGHT_NORMAL);
}

Renderer::~Renderer() {
    if (!impl_) return;
    impl_->release_bitmap();
    if (impl_->dc) ::DeleteDC(impl_->dc);
    const bool com = impl_->com;
    impl_.reset();  // releases every interface before COM goes
    if (com) ::CoUninitialize();
}

size_t Renderer::missing_glyphs(const std::string& text) {
    const std::wstring wide = widen(text);
    ComPtr<IDWriteTextLayout> line;
    check(impl_->write->CreateTextLayout(wide.c_str(), static_cast<UINT32>(wide.size()),
                                         impl_->title_format.Get(), 100000.0f, 100.0f, &line),
          "CreateTextLayout");
    GlyphCounter counter;
    check(line->Draw(nullptr, &counter, 0, 0), "Draw");
    return counter.missing;
}

void Renderer::render(const Frame& f, std::vector<uint32_t>& pixels) {
    Impl& i = *impl_;
    if (f.width <= 0 || f.height <= 0 || f.width > 4096 || f.height > 1024) {
        throw std::runtime_error("bad HUD size");
    }
    i.resize(f.width, f.height);
    std::memset(i.bits, 0, size_t{4} * f.width * f.height);
    const RECT bounds{0, 0, f.width, f.height};
    check(i.target->BindDC(i.dc, &bounds), "BindDC");
    i.load_art(f);

    ComPtr<ID2D1SolidColorBrush> brush;
    i.target->BeginDraw();
    // Everything is laid out in the 300 x 52 design space. No box: a shade that
    // fades out behind the text, a slanted accent and shadowed lettering.
    i.target->SetTransform(D2D1::Matrix3x2F::Scale(f.scale, f.scale));
    i.target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    check(i.target->CreateSolidColorBrush(colour(0x0b0514), &brush), "brush");

    // A filled parallelogram leaning like the game's tabs.
    auto slant = [&](float x, float top, float width, float bottom, float lean,
                     ID2D1Brush* with) {
        ComPtr<ID2D1PathGeometry> shape;
        ComPtr<ID2D1GeometrySink> sink;
        check(i.d2d->CreatePathGeometry(&shape), "geometry");
        check(shape->Open(&sink), "geometry sink");
        sink->BeginFigure({x + lean, top}, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine({x + lean + width, top});
        sink->AddLine({x + width, bottom});
        sink->AddLine({x, bottom});
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        check(sink->Close(), "geometry close");
        i.target->FillGeometry(shape.Get(), with);
    };
    {
        const D2D1_GRADIENT_STOP stops[] = {{0.0f, colour(0x0b0514, 0.78f)},
                                            {0.6f, colour(0x0b0514, 0.55f)},
                                            {1.0f, colour(0x0b0514, 0.0f)}};
        ComPtr<ID2D1GradientStopCollection> list;
        ComPtr<ID2D1LinearGradientBrush> shade;
        check(i.target->CreateGradientStopCollection(stops, 3, &list), "gradient");
        check(i.target->CreateLinearGradientBrush(
                  D2D1::LinearGradientBrushProperties({0, 0}, {kDesignWidth, 0}), list.Get(),
                  &shade),
              "gradient brush");
        slant(2, 3, kDesignWidth - 10, kDesignHeight - 3, 8, shade.Get());
    }
    brush->SetColor(colour(f.accent));
    slant(0, 3, 4, kDesignHeight - 3, 8, brush.Get());

    float left = 16;
    const D2D1_RECT_F tile = D2D1::RectF(14, 8, 50, 44);
    if (i.art) {
        i.target->DrawBitmap(i.art.Get(), tile);
        i.target->DrawRectangle(tile, brush.Get(), 1.0f);
        left = 58;
    } else if (f.art_slot) {
        // Players without artwork still get a tile: a note on the accent colour.
        brush->SetColor(colour(f.accent, 0.40f));
        i.target->FillRectangle(tile, brush.Get());
        brush->SetColor(colour(0xffffff));
        i.target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(28, 34), 4.5f, 3.5f), brush.Get());
        i.target->FillRectangle(D2D1::RectF(30.5f, 17, 32.5f, 34), brush.Get());
        i.target->DrawLine(D2D1::Point2F(31.5f, 18), D2D1::Point2F(39, 23), brush.Get(), 2.5f);
        left = 58;
    }
    const float right = kDesignWidth - 12;
    auto line = [&](std::wstring wide, IDWriteTextFormat* format, float top,
                    float height, uint32_t rgb) {
        if (wide.empty()) return;
        auto draw = [&](float dx, float dy, D2D1_COLOR_F with, D2D1_DRAW_TEXT_OPTIONS options) {
            brush->SetColor(with);
            // windows.h renames DrawText the same way in d2d1.h and here.
            i.target->DrawText(wide.c_str(), static_cast<UINT32>(wide.size()), format,
                                D2D1::RectF(left + dx, top + dy, right + dx, top + height + dy),
                                brush.Get(), options);
        };
        // A hard shadow keeps white readable over bright road and sky.
        draw(1.2f, 1.2f, colour(0x000000, 0.75f), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        draw(0, 0, colour(rgb),
             static_cast<D2D1_DRAW_TEXT_OPTIONS>(D2D1_DRAW_TEXT_OPTIONS_CLIP |
                                                 D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT));
    };
    const bool bar = f.progress.has_value();
    const float shift = bar ? 0.0f : 3.0f;
    std::wstring title = widen(f.title);
    // Headings in the game are capitals.
    if (!title.empty()) ::CharUpperBuffW(title.data(), static_cast<DWORD>(title.size()));
    line(std::move(title), i.title_format.Get(), 5 + shift, 24, 0xffffff);
    line(widen(f.artist), i.artist_format.Get(), 25 + shift, 17, 0xe4d7f5);
    if (bar) {
        brush->SetColor(colour(0xffffff, 0.22f));
        slant(left, 43, right - left - 2, 46, 2, brush.Get());
        const float length = (right - left - 2) * std::clamp(*f.progress, 0.0f, 1.0f);
        if (length > 0.5f) {
            brush->SetColor(colour(f.accent));
            slant(left, 43, length, 46, 2, brush.Get());
        }
    }
    check(i.target->EndDraw(), "EndDraw");
    ::GdiFlush();
    pixels.assign(i.bits, i.bits + size_t{1} * f.width * f.height);
}

void* find_own_game_window() {
    struct Search {
        DWORD process;
        HWND best = nullptr;
        long long area = 0;
    } search{::GetCurrentProcessId()};
    ::EnumWindows(
        [](HWND window, LPARAM parameter) -> BOOL {
            auto& state = *reinterpret_cast<Search*>(parameter);
            DWORD process = 0;
            ::GetWindowThreadProcessId(window, &process);
            if (process != state.process || !::IsWindowVisible(window) || ::IsIconic(window) ||
                (::GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
                return TRUE;
            }
            RECT client{};
            if (!::GetClientRect(window, &client)) return TRUE;
            const long long area = 1LL * client.right * client.bottom;
            if (client.right >= 320 && client.bottom >= 240 && area > state.area) {
                state.best = window;
                state.area = area;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.best;
}

Overlay::Overlay(Deps deps) : deps_(std::move(deps)) {
    if (!deps_.game_window) deps_.game_window = [] { return find_own_game_window(); };
}

Overlay::~Overlay() { stop(); }

void Overlay::start() {
    if (running_.exchange(true)) return;
    thread_ = std::thread([this] {
        guards::hud.run([this] { run(); });
    });
}

void Overlay::stop() {
    running_ = false;
    if (thread_.joinable()) thread_.join();
}

bool Overlay::preview() {
    if (!running_ || guards::hud.failed() || !deps_.game_window()) return false;
    preview_requested_ = true;
    return true;
}

namespace {

LRESULT CALLBACK hud_proc(HWND window, UINT message, WPARAM wide, LPARAM longer) {
    // Clicks and the mouse pass through to the game.
    if (message == WM_NCHITTEST) return HTTRANSPARENT;
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return ::DefWindowProcW(window, message, wide, longer);
}

// Owns the window for as long as the thread runs, however it ends.
struct Window {
    HWND handle = nullptr;
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ previous = nullptr;
    uint32_t* bits = nullptr;
    int width = 0, height = 0;

    ~Window() {
        if (handle) ::DestroyWindow(handle);
        if (dc && previous) ::SelectObject(dc, previous);
        if (bitmap) ::DeleteObject(bitmap);
        if (dc) ::DeleteDC(dc);
    }

    void create() {
        WNDCLASSEXW type{};
        type.cbSize = sizeof(type);
        type.lpfnWndProc = hud_proc;
        HMODULE module = nullptr;
        ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                 GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             reinterpret_cast<LPCWSTR>(&hud_proc), &module);
        type.hInstance = module;
        type.lpszClassName = kWindowClass;
        if (!::RegisterClassExW(&type) && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            throw std::runtime_error("RegisterClass failed");
        }
        handle = ::CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST |
                                       WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                   kWindowClass, L"RadioX Now Playing", WS_POPUP, 0, 0, 1, 1,
                                   nullptr, nullptr, module, nullptr);
        if (!handle) throw std::runtime_error("CreateWindow failed");
        dc = ::CreateCompatibleDC(nullptr);
        if (!dc) throw std::runtime_error("CreateCompatibleDC failed");
    }

    void show(const std::vector<uint32_t>& pixels, int w, int h, POINT at, BYTE alpha) {
        if (w != width || h != height) {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(info.bmiHeader);
            info.bmiHeader.biWidth = w;
            info.bmiHeader.biHeight = -h;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            void* memory = nullptr;
            HBITMAP next = ::CreateDIBSection(dc, &info, DIB_RGB_COLORS, &memory, nullptr, 0);
            if (!next) throw std::runtime_error("CreateDIBSection failed");
            HGDIOBJ old = ::SelectObject(dc, next);
            if (bitmap) ::DeleteObject(bitmap);
            else previous = old;
            bitmap = next;
            bits = static_cast<uint32_t*>(memory);
            width = w;
            height = h;
        }
        std::memcpy(bits, pixels.data(), pixels.size() * 4);
        SIZE size{w, h};
        POINT origin{0, 0};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
        if (!::UpdateLayeredWindow(handle, nullptr, &at, &size, dc, &origin, 0, &blend,
                                   ULW_ALPHA)) {
            throw std::runtime_error("UpdateLayeredWindow failed");
        }
    }
};

}  // namespace

void Overlay::run() {
    // Positions in real pixels on every monitor.
    ::SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Window window;
    std::unique_ptr<Renderer> renderer;  // created on first use
    Timeline timeline;
    std::vector<uint32_t> pixels;
    std::string drawn;
    bool shown = false;
    uint64_t raised = 0;

    while (running_.load(std::memory_order_acquire)) {
        const Settings settings = deps_.settings();
        Inputs in = deps_.inputs();
        const HWND game = static_cast<HWND>(deps_.game_window());
        if (!deps_.fills_window_state) {
            in.now_ms = ::GetTickCount64();
            in.game_window = game != nullptr;
            DWORD foreground = 0;
            if (const HWND front = ::GetForegroundWindow()) {
                ::GetWindowThreadProcessId(front, &foreground);
            }
            in.game_foreground = game && foreground == ::GetCurrentProcessId();
        }
        if (preview_requested_.exchange(false)) timeline.preview(in.now_ms);
        const Decision decision = timeline.update(in, settings);

        RECT client{};
        POINT corner{0, 0};
        if (decision.visible && game && ::GetClientRect(game, &client) &&
            ::ClientToScreen(game, &corner) && client.right > 0 && client.bottom > 0) {
            const Layout box = layout(client.right, client.bottom, settings);
            if (!window.handle) window.create();
            if (!renderer) renderer = std::make_unique<Renderer>();

            Frame frame;
            frame.title = in.title.empty() ? "RadioX preview" : in.title;
            frame.artist = in.title.empty() ? "This is where the artist goes" : in.artist;
            frame.art_slot = settings.art;
            if (settings.art && deps_.art) deps_.art(frame.art_key, frame.art);
            frame.progress = decision.progress;
            parse_colour(settings.accent, frame.accent);
            frame.scale = box.scale;
            frame.width = box.box.width;
            frame.height = box.box.height;
            const POINT at{corner.x + box.box.x, corner.y + box.box.y};
            const BYTE alpha = static_cast<BYTE>(settings.opacity * 255 / 100);
            // Redrawn only when something visible changed; the bar in 1/400 steps.
            std::string key = frame.title + '\x1f' + frame.artist + '\x1f' + frame.art_key +
                              (frame.art_slot ? "+art" : "") + '\x1f' + settings.accent + '\x1f' +
                              std::to_string(frame.width) + 'x' + std::to_string(frame.height) +
                              ',' + std::to_string(at.x) + ',' + std::to_string(at.y) + ',' +
                              std::to_string(alpha) + ',' +
                              std::to_string(frame.progress
                                                 ? static_cast<int>(*frame.progress * 400)
                                                 : -1);
            if (key != drawn || !shown) {
                renderer->render(frame, pixels);
                window.show(pixels, frame.width, frame.height, at, alpha);
                drawn = std::move(key);
            }
            // Stays above the game, which may itself be topmost.
            if (!shown || in.now_ms - raised > 1000) {
                ::SetWindowPos(window.handle, HWND_TOPMOST, 0, 0, 0, 0,
                               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
                raised = in.now_ms;
                shown = true;
            }
        } else if (shown) {
            ::ShowWindow(window.handle, SW_HIDE);
            shown = false;
        }

        MSG message;
        while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            ::DispatchMessageW(&message);
        }
        // Slower while hidden.
        std::this_thread::sleep_for(std::chrono::milliseconds(shown ? 50 : 150));
    }
}

}  // namespace bridge::hud
