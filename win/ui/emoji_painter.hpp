#pragma once

#include <d2d1.h>
#include <dwrite.h>
#include <cstdint>
#include <string>
#include <string_view>

namespace baizhi {
// Load the Windows color font renderer only on demand. Normal pinyin uses GDI.
class EmojiPainter {
    HMODULE graphics_ = LoadLibraryExW(L"d2d1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE text_ = LoadLibraryExW(L"dwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ID2D1Factory* factory_{};
    IDWriteFactory* writer_{};
    ID2D1DCRenderTarget* target_{};
    ID2D1SolidColorBrush* ink_{};
    IDWriteTextFormat* format_{};

public:
    explicit EmojiPainter(int fontHeight) {
        using CreateFactory = HRESULT (WINAPI*)(D2D1_FACTORY_TYPE, REFIID,
                                                  const D2D1_FACTORY_OPTIONS*, void**);
        if (!graphics_ || !text_) return;
        auto create = reinterpret_cast<CreateFactory>(GetProcAddress(graphics_, "D2D1CreateFactory"));
        auto write = reinterpret_cast<decltype(&DWriteCreateFactory)>(GetProcAddress(text_, "DWriteCreateFactory"));
        if (!create || !write ||
            FAILED(create(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr,
                          reinterpret_cast<void**>(&factory_))) ||
            FAILED(write(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                         reinterpret_cast<IUnknown**>(&writer_)))) return;
        const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
        if (FAILED(factory_->CreateDCRenderTarget(&props, &target_)) ||
            FAILED(target_->CreateSolidColorBrush(D2D1::ColorF(0u), &ink_)) ||
            FAILED(writer_->CreateTextFormat(L"Segoe UI Emoji", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                             float(fontHeight), L"zh-CN", &format_))) return;
        format_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        format_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        format_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

    EmojiPainter(const EmojiPainter&) = delete;
    EmojiPainter& operator=(const EmojiPainter&) = delete;
    ~EmojiPainter() {
        if (format_) format_->Release();
        if (ink_) ink_->Release();
        if (target_) target_->Release();
        if (writer_) writer_->Release();
        if (factory_) factory_->Release();
        if (text_) FreeLibrary(text_);
        if (graphics_) FreeLibrary(graphics_);
    }
    bool draw(HDC dc, RECT r, std::wstring_view s, std::uint32_t fill, std::uint32_t text) {
        if (!format_ || IsRectEmpty(&r) || FAILED(target_->BindDC(dc, &r))) return false;
        target_->BeginDraw();
        target_->Clear(D2D1::ColorF(fill));
        ink_->SetColor(D2D1::ColorF(text));
        auto box = D2D1::RectF(0, 0, float(r.right - r.left), float(r.bottom - r.top));
        target_->DrawText(s.data(), static_cast<UINT32>(s.size()), format_, box, ink_,
                          D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        return SUCCEEDED(target_->EndDraw());
    }
    // Bind and present once per mouse move, not once per visible cell.
    bool grid(HDC dc,RECT area,const RECT* cells,const std::wstring* words,int count,
              int selected,int hovered,float radius,std::uint32_t paper,std::uint32_t text,
              std::uint32_t highlight,std::uint32_t hover) {
        if (!format_ || IsRectEmpty(&area) || FAILED(target_->BindDC(dc,&area))) return false;
        target_->BeginDraw();
        target_->Clear(D2D1::ColorF(paper));
        for (int i=0;i<count;++i) {
            const auto& cell=cells[i];
            auto box=D2D1::RectF(float(cell.left-area.left),float(cell.top-area.top),
                                 float(cell.right-area.left),float(cell.bottom-area.top));
            if (i==selected || i==hovered) {
                ink_->SetColor(D2D1::ColorF(i==selected ? highlight : hover));
                target_->FillRoundedRectangle(D2D1::RoundedRect(box,radius,radius),ink_);
            }
            ink_->SetColor(D2D1::ColorF(text));
            target_->DrawText(words[i].data(),UINT32(words[i].size()),format_,box,ink_,
                              D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT | D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
        return SUCCEEDED(target_->EndDraw());
    }
};
} // namespace baizhi
