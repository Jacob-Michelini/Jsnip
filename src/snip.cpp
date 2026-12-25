#include "snip.h"
#include <ole2.h>
#include <cstring>
#include <limits>

namespace js {
using namespace Gdiplus;

RECT selection(POINT a, POINT b, int w, int h) {
    return {std::clamp<LONG>(std::min(a.x,b.x), 0, w),
            std::clamp<LONG>(std::min(a.y,b.y), 0, h),
            std::clamp<LONG>(std::max(a.x,b.x), 0, w),
            std::clamp<LONG>(std::max(a.y,b.y), 0, h)};
}

void Surface::swap(Surface &o) noexcept {
    std::swap(dc_, o.dc_);
    std::swap(handle_, o.handle_);
    std::swap(original_, o.original_);
    std::swap(data_, o.data_);
    std::swap(w_, o.w_);
    std::swap(h_, o.h_);
}

void Surface::reset() {
    if (dc_ && original_) SelectObject(dc_, original_);
    if (handle_) DeleteObject(handle_);
    if (dc_) DeleteDC(dc_);
    handle_ = nullptr;
    original_ = nullptr;
    data_ = nullptr;
    dc_ = nullptr;
    w_ = h_ = 0;
}

bool Surface::resize(int w, int h) {
    if (w <= 0 || h <= 0 || std::uint64_t(w)*h > INT_MAX / sizeof(Pixel)) return false;
    if (*this && w == w_ && h == h_) return true;
    reset();
    BITMAPINFO info{};
    auto &hdr = info.bmiHeader;
    hdr.biSize = sizeof(hdr);
    hdr.biWidth = w;
    hdr.biHeight = -h;
    hdr.biPlanes = 1;
    hdr.biBitCount = 32;
    hdr.biCompression = BI_RGB;
    dc_ = CreateCompatibleDC(nullptr);
    if (!dc_) return false;
    void *bits = nullptr;
    handle_ = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!handle_ || !(original_ = SelectObject(dc_,handle_))) {
        reset();
        return false;
    }
    data_ = static_cast<Pixel *>(bits);
    w_ = w;
    h_ = h;
    return true;
}

bool Surface::snapshot(HDC source, RECT area, DWORD flags) {
    if (!source || !resize(width(area),height(area))) return false;
    if (!BitBlt(dc_,0,0,w_,h_,source,area.left,area.top,flags)) {
        reset();
        return false;
    }
    GdiFlush();
    return true;
}

Surface Surface::crop(RECT r) const {
    Surface result;
    RECT clipped{}, limits = bounds();
    if (*this && IntersectRect(&clipped, &limits, &r))
        result.snapshot(dc_,clipped);
    return result;
}

Stroke::Stroke(std::initializer_list<PointF> samples, Pixel c, float size)
    : color(c), thickness(size) {
    for (auto p:samples) append(p);
}

// A 1:2:1 filter suppresses hand jitter. Fade it out across long segments
// and cap the movement of any one sample, preserving deliberate corners.
static PointF smooth(PointF a, PointF b, PointF c) {
    const float spacing=std::max(std::hypot(a.X-b.X,a.Y-b.Y),std::hypot(c.X-b.X,c.Y-b.Y));
    if (spacing>=14.f) return b;
    const float dx=(a.X+c.X-2*b.X)*0.25f, dy=(a.Y+c.Y-2*b.Y)*0.25f;
    const float weight=std::min(1.f,(14.f-spacing)/7)*1.5f/std::max(1.5f,std::hypot(dx,dy));
    return {b.X+weight*dx,b.Y+weight*dy};
}

void Stroke::bend(PointF prior, PointF tip, PointF next) {
    auto trim=[](PointF a, PointF b) {
        const float dx=b.X-a.X, dy=b.Y-a.Y;
        const auto length=std::hypot(dx,dy);
        if (length<=10.f) return PointF((a.X+b.X)/2,(a.Y+b.Y)/2);
        const float radius=std::clamp(10.f-length/2,3.f,5.f);
        return PointF(a.X+radius*dx/length,a.Y+radius*dy/length);
    };
    auto control=[](PointF p, PointF bend) {
        return PointF((p.X+2*bend.X)/3,(p.Y+2*bend.Y)/3);
    };
    if (path.size()>1) {
        // Match the preceding tangent to the corrected point.
        path.back()=trim(prior,tip);
        path[path.size()-2]=control(path.back(),prior);
    }
    const auto start=path.back(), enter=trim(tip,prior), leave=trim(tip,next);
    if (start.X!=enter.X || start.Y!=enter.Y)
        path.insert(path.end(),{start,enter,enter});
    path.insert(path.end(),{control(enter,tip),control(leave,tip),leave});
}

void Stroke::append(PointF next) {
    if (path.empty()) {
        path.push_back(next);
        anchor_=previousSample_=filtered_=next;
        return;
    }
    const auto sample=path.back();
    if (next.X==sample.X && next.Y==sample.Y) return;
    if (path.size()>1) {
        // Two local passes give dense samples weights 1:4:6:4:1. Rebuild
        // only the provisional tail so input never waits for future samples.
        const auto tip=smooth(previousSample_,sample,next);
        path.resize(stable_);
        if (hasBend_) {
            const auto settled=smooth(older_,filtered_,tip);
            bend(anchor_,settled,tip);
            anchor_=settled;
            stable_=path.size();
        }
        bend(anchor_,tip,next);
        older_=filtered_;
        filtered_=tip;
        hasBend_=true;
    }
    previousSample_=sample;
    path.insert(path.end(),{path.back(),next,next});
}

void drawStroke(Graphics &g, const Stroke &s) {
    if (s.path.empty()) return;
    const Color c(0xff000000u | s.color);
    if (s.path.size() == 1) {
        SolidBrush b(c);
        float r = s.thickness * 0.5f;
        g.FillEllipse(&b, s.path[0].X-r, s.path[0].Y-r, s.thickness, s.thickness);
        return;
    }
    Pen pen(c, s.thickness);
    pen.SetLineJoin(LineJoinRound);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    g.DrawBeziers(&pen, s.path.data(), static_cast<INT>(s.path.size()));
}

void History::commit(Stroke stroke) {
    if (stroke.path.empty()) return;
    stroke.revision = ++sequence_;
    strokes_.resize(count_);
    strokes_.push_back(std::move(stroke));
    ++count_;
}

void History::draw(Graphics &g) const {
    for (size_t i=0; i<count_; ++i) drawStroke(g, strokes_[i]);
}

void View::position(RECT area, int w, int h) {
    if (w <= 0 || h <= 0) return;
    const float aw = float(std::max(width(area),1)), ah = float(std::max(height(area),1));
    if (fit) scale = std::min({1.f, aw/w, ah/h});
    const float iw = w*scale, ih = h*scale;
    const float mx = std::max(0.f,(iw-aw)*0.5f), my = std::max(0.f,(ih-ah)*0.5f);
    panX = std::clamp(panX,-mx,mx);
    panY = std::clamp(panY,-my,my);
    image = RectF(std::round(area.left + (aw-iw)*0.5f + panX),
                  std::round(area.top + (ah-ih)*0.5f + panY), iw, ih);
}

void View::zoom(RECT area, int w, int h, float factor, PointF anchor) {
    auto point = toImage(anchor);
    const float minimum = std::min({0.05f,float(std::max(1,width(area)))/w,
                                          float(std::max(1,height(area)))/h});
    scale = std::clamp(scale*factor,minimum,16.f);
    fit = false;
    panX = anchor.X - (area.left + area.right)*0.5f - (point.X - w*0.5f)*scale;
    panY = anchor.Y - (area.top + area.bottom)*0.5f - (point.Y - h*0.5f)*scale;
    position(area,w,h);
}

Surface Document::flatten() const {
    auto output = image.crop(image.bounds());
    if (output && ink.canUndo()) {
        Graphics g(output.dc());
        g.SetSmoothingMode(SmoothingModeAntiAlias8x8);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        ink.draw(g);
    }
    GdiFlush();
    return output;
}

template<class Destination>
static bool encodeImage(const Surface &image, Destination destination, SaveFormat format) {
    const bool jpeg=format==SaveFormat::Jpeg;
    const auto mime=jpeg ? L"image/jpeg" : L"image/png";
    UINT count = 0, bytes = 0;
    if (GetImageEncodersSize(&count,&bytes) != Ok || bytes == 0) return false;
    std::vector<BYTE> storage(bytes);
    auto encoders = reinterpret_cast<ImageCodecInfo *>(storage.data());
    if (GetImageEncoders(count,bytes,encoders) != Ok) return false;
    for (UINT i=0; i<count; ++i) {
        if (wcscmp(encoders[i].MimeType,mime) != 0) continue;
        GdiFlush();
        Bitmap b(image.w(),image.h(),image.w()*4,PixelFormat32bppRGB,
                 reinterpret_cast<BYTE *>(image.pixels()));
        ULONG quality=90;
        EncoderParameters options{};
        options.Count=1;
        options.Parameter[0]={EncoderQuality,1,EncoderParameterValueTypeLong,&quality};
        return b.Save(destination,&encoders[i].Clsid,jpeg ? &options : nullptr) == Ok;
    }
    return false;
}

// Finish writing in the destination directory before replacing an existing file.
bool saveImage(const Surface &image, const std::wstring &path, SaveFormat format) {
    if (!image || path.empty()) return false;
    const auto tmp = path + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE reserve = CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL,nullptr);
    if (reserve == INVALID_HANDLE_VALUE) return false;
    CloseHandle(reserve);
    if (encodeImage(image,tmp.c_str(),format) &&
        MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(tmp.c_str());
    return false;
}

// CF_DIB with a positive height uses bottom-up scanlines. Making the unused
// byte opaque also supports paste targets that interpret it as an alpha channel.
static HGLOBAL makeDib(int w,int h,const BYTE *pixels,int stride) {
    const auto bytes = size_t(w)*h*sizeof(Pixel);
    auto data = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(BITMAPINFOHEADER) + bytes);
    if (!data) return nullptr;
    auto header = static_cast<BITMAPINFOHEADER *>(GlobalLock(data));
    if (!header) { GlobalFree(data); return nullptr; }
    header->biSize = sizeof(*header);
    header->biWidth = w;
    header->biHeight = h;
    header->biPlanes = 1;
    header->biBitCount = 32;
    header->biCompression = BI_RGB;
    header->biSizeImage = static_cast<DWORD>(bytes);
    auto dest = reinterpret_cast<Pixel *>(header+1);
    for (int y=h-1; y>=0; --y) {
        const auto row = reinterpret_cast<const Pixel *>(pixels+std::ptrdiff_t(y)*stride);
        for (int x=0; x<w; ++x) *dest++ = row[x] | 0xff000000u;
    }
    GlobalUnlock(data);
    return data;
}

// Bitmap-only paste targets should see the same pixels as the JPEG file.
static HGLOBAL jpegDib(IStream *stream, int w, int h) {
    if (FAILED(stream->Seek({},STREAM_SEEK_SET,nullptr))) return nullptr;
    Bitmap decoded(stream);
    Rect area(0,0,w,h);
    BitmapData bits{};
    if (decoded.LockBits(&area,ImageLockModeRead,PixelFormat32bppRGB,&bits)!=Ok) return nullptr;
    auto data=makeDib(w,h,static_cast<const BYTE *>(bits.Scan0),bits.Stride);
    decoded.UnlockBits(&bits);
    return data;
}

ClipboardImage::ClipboardImage(const Surface &image,SaveFormat choice) {
    if (!image) return;
    const bool jpeg=choice==SaveFormat::Jpeg;
    format=RegisterClipboardFormatW(jpeg ? L"JFIF" : L"PNG");
    IStream *stream=nullptr;
    if (!format || FAILED(CreateStreamOnHGlobal(nullptr,FALSE,&stream))) return;
    const bool ok=encodeImage(image,stream,choice);
    // The stream can reallocate its movable block during encoding.
    GetHGlobalFromStream(stream,&encoded);
    if (ok && encoded) {
        dib=jpeg ? jpegDib(stream,image.w(),image.h())
                 : makeDib(image.w(),image.h(),reinterpret_cast<const BYTE *>(image.pixels()),image.w()*4);
    }
    stream->Release();
}

ClipboardImage::~ClipboardImage() {
    if (encoded) GlobalFree(encoded);
    if (dib) GlobalFree(dib);
}

bool copyImage(HWND owner, const Surface &image, SaveFormat format) {
    ClipboardImage data(image,format);
    if (!data.encoded || !data.dib) return false;
    for (int i=0; i<6; ++i) {
        if (OpenClipboard(owner)) {
            if (EmptyClipboard() && SetClipboardData(data.format,data.encoded)) {
                data.encoded=nullptr; // Windows owns each successfully posted block.
                if (SetClipboardData(CF_DIB,data.dib)) data.dib=nullptr;
            }
            CloseClipboard();
            return !data.encoded && !data.dib;
        }
        Sleep(10);
    }
    return false;
}
} // namespace js
