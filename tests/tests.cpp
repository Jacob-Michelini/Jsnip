#include "editor.h"
#include "overlay.h"
#include <ole2.h>
#include <cstdio>
#include <stdexcept>

using namespace js;

static void require(bool ok, const char *what) {
    if (!ok) throw std::runtime_error(what);
}

static Surface pattern(int w, int h) {
    Surface image;
    require(image.resize(w,h),"allocate surface");
    for (int y=0; y<h; ++y)
        for (int x=0; x<w; ++x)
            image.pixels()[y*w+x] = Pixel((x&255)<<16 | (y&255)<<8 | 0x64);
    return image;
}

static void captureTests() {
    RECT r=selection({6,5},{2,1},8,6);
    require(width(r)==4 && height(r)==4 && r.left==2 && r.top==1,"reverse drag");
    auto all=selection({200,-10},{-40,20},8,6);
    require(width(all)==8 && height(all)==6,"selection clamped to virtual screen");
    Surface frame;
    auto source=pattern(8,6);
    require(frame.snapshot(source.dc(),source.bounds()),"snapshot");
    std::fill_n(source.pixels(),48,0u);
    auto crop=frame.crop(r);
    require(crop && crop.w()==4 && crop.h()==4 && crop.pixels()[0]==0x020164 &&
            crop.pixels()[15]==0x050464,"frozen crop after source changes");
    require(!frame.crop(selection({4,4},{4,5},8,6)),"empty drag");
    require(!frame.crop({9,0,12,6}),"outside frame");
    auto one=frame.crop({7,5,8,6});
    require(one && one.pixels()[0]==0x070564,"last pixel");
    auto before=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    for (int i=0; i<500; ++i) {
        auto piece=frame.crop(r);
        Surface moved=std::move(piece);
        require(moved && !piece,"move ownership");
    }
    require(before==GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS),"GDI handle leak");
    std::puts("PASS  frozen pixels, clipping, reversed and empty selections, GDI lifetime");
}

static void selectionPreviewTests() {
    constexpr int w=260,h=180;
    Surface frozen, preview;
    require(frozen.resize(w,h) && preview.resize(w,h),"selection preview allocation");
    std::fill_n(frozen.pixels(),w*h,0xffffffu);
    auto bounds=frozen.bounds();
    // The same back buffer is reused while dragging. Repaint only the parts
    // outside the common interior to model a disjoint WM_PAINT update.
    for (int edge:{1,2,3,4}) {
        RECT previous{};
        const RECT steps[]={{}, {22,13,219,143}, {22,13,220,144}, {22,13,118,138},
                            {22,13,23,14}, {0,0,w,h}, {100,51,w,130}, {}};
        for (RECT region:steps) {
            RECT common{};
            if (IntersectRect(&common,&previous,&region)) {
                InflateRect(&common,-8,-8);
                if (!IsRectEmpty(&common))
                    ExcludeClipRect(preview.dc(),common.left,common.top,common.right,common.bottom);
            }
            renderSelection(preview,frozen,bounds,region,edge);
            SelectClipRgn(preview.dc(),nullptr);
            GdiFlush();
            for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
                const auto actual=preview.pixels()[y*w+x]&0xffffffu;
                int left=std::max(0,int(region.left)-edge), right=std::min(w,int(region.right)+edge);
                int top=std::max(0,int(region.top)-edge), bottom=std::min(h,int(region.bottom)+edge);
                bool outside=IsRectEmpty(&region) || x<left || y<top || x>=right || y>=bottom;
                bool border=x<left+edge || y<top+edge || x>=right-edge || y>=bottom-edge;
                if (outside) require(actual==0x808080 || actual==0x7f7f7f,"dimmed area restored");
                else if (border) require(actual==ui::accent,"solid uniform capture border");
                else require(actual==0xffffff,"unchanged selected interior");
                require(frozen.pixels()[y*w+x]==0xffffff,"selection never touches source");
            }
            previous=region;
        }
    }
    std::puts("PASS  full and partial repaints, 1-4 px borders, desktop edges, shrinking and clearing");
}

static void exportTests() {
    Document doc;
    doc.image=pattern(100,70);
    doc.ink.commit({{{10,20},{40,20},{45,22}},0xff4a51,6});
    auto output=doc.flatten();
    require(output.w()==100 && output.h()==70,"full image export");
    require((output.pixels()[2020]&0xffffff)==0xff4a51,"stroke in output");
    require(doc.image.pixels()[2020]==0x141464,"original preserved");
    doc.markExported();
    require(!doc.dirty(),"export state");
    doc.ink.undo();
    require(doc.dirty() && doc.ink.canRedo() && !doc.ink.canUndo(),"undo state");
    doc.ink.redo();
    require(!doc.dirty(),"redo restores exported revision");
    doc.ink.undo();
    doc.ink.commit({{{27,32}},0x11f553,9});
    require(doc.dirty() && !doc.ink.canRedo(),"new stroke branches history");
    auto dot=doc.flatten();
    require((dot.pixels()[3227]&0xffffff)==0x11f553,"single click dot");

    ClipboardImage png(output,SaveFormat::Png);
    require(png.dib && png.encoded && png.format==RegisterClipboardFormatW(L"PNG"),"PNG clipboard formats");
    auto header=static_cast<BITMAPINFOHEADER *>(GlobalLock(png.dib));
    require(header && header->biWidth==100 && header->biHeight==70 &&
            header->biBitCount==32 && header->biSizeImage==28000,"clipboard metadata");
    auto pixels=reinterpret_cast<Pixel *>(header+1);
    require(pixels[0]==0xff004564 && pixels[6900]==0xff000064 &&
            pixels[4920]==0xffff4a51,"clipboard row order and opacity");
    GlobalUnlock(png.dib);
    ClipboardImage jpeg(output,SaveFormat::Jpeg);
    require(jpeg.dib && jpeg.encoded && jpeg.format==RegisterClipboardFormatW(L"JFIF"),"JPEG clipboard formats");
    for (auto data:{&png,&jpeg}) {
        IStream *stream=nullptr;
        require(CreateStreamOnHGlobal(data->encoded,FALSE,&stream)==S_OK,"read clipboard stream");
        {
            Gdiplus::Bitmap decoded(stream);
            GUID format{};
            const auto &expected=data==&png ? Gdiplus::ImageFormatPNG : Gdiplus::ImageFormatJPEG;
            require(decoded.GetRawFormat(&format)==Gdiplus::Ok && IsEqualGUID(format,expected),
                    "clipboard encoding matches selected format");
            require(decoded.GetWidth()==100 && decoded.GetHeight()==70,"clipboard dimensions");
            auto info=static_cast<BITMAPINFOHEADER *>(GlobalLock(data->dib));
            require(info && info->biWidth==100 && info->biHeight==70,"fallback dimensions");
            auto bits=reinterpret_cast<Pixel *>(info+1);
            bool differs=false;
            for (int y=0;y<70;++y) for (int x=0;x<100;++x) {
                Color c;
                require(decoded.GetPixel(x,y,&c)==Gdiplus::Ok &&
                        c.GetValue()==bits[(69-y)*100+x],"fallback bitmap matches encoded image");
                differs|=(c.GetValue()&0xffffffu)!=(output.pixels()[y*100+x]&0xffffffu);
            }
            require(differs==(data==&jpeg),"PNG exact and JPEG compressed");
            GlobalUnlock(data->dib);
        }
        stream->Release();
    }
    std::wstring file=L"jsnip-roundtrip-"+std::to_wstring(GetCurrentProcessId())+L".png";
    require(saveImage(dot,file,SaveFormat::Png) && saveImage(output,file,SaveFormat::Png),"save and replace PNG");
    {
        Gdiplus::Bitmap image(file.c_str());
        Color c;
        require(image.GetWidth()==100 && image.GetHeight()==70,"PNG dimensions");
        require(image.GetPixel(20,20,&c)==Gdiplus::Ok && c.GetValue()==0xffff4a51,"PNG stroke and alpha");
        require(image.GetPixel(0,0,&c)==Gdiplus::Ok && c.GetValue()==0xff000064,"PNG original pixel");
    }
    require(DeleteFileW(file.c_str())!=0,"release saved PNG");
    file.replace(file.size()-3,3,L"jpg");
    require(saveImage(output,file,SaveFormat::Jpeg),"save JPEG");
    {
        Gdiplus::Bitmap image(file.c_str());
        GUID format{};
        Color c;
        require(image.GetRawFormat(&format)==Gdiplus::Ok && IsEqualGUID(format,Gdiplus::ImageFormatJPEG),
                "JPEG encoding");
        require(image.GetWidth()==100 && image.GetHeight()==70,"JPEG dimensions");
        require(image.GetPixel(20,20,&c)==Gdiplus::Ok && c.GetRed()>215 && c.GetBlue()<125,
                "JPEG includes pen marks");
    }
    require(DeleteFileW(file.c_str())!=0,"release saved JPEG");
    require((output.pixels()[2020]&0xffffff)==0xff4a51,"JPEG export preserves original pixels");
    std::puts("PASS  pen lines and dots, revision history, clipboard layout, PNG and JPEG round-trips");
}

static void viewTests() {
    View view;
    auto area=box(10,30,500,300);
    view.position(area,1000,400);
    require(view.scale==0.5f && view.image.X==10 && view.image.Y==80,"scale and center");
    const PointF cursor{150,180};
    auto before=view.toImage(cursor);
    view.zoom(area,1000,400,2,cursor);
    auto after=view.toImage(cursor);
    require(std::abs(before.X-after.X)<1 && std::abs(before.Y-after.Y)<1,"zoom around pointer");
    view.panX=10000;
    view.position(area,1000,400);
    require(view.image.X==10,"pan clamps at image bounds");
    std::puts("PASS  fit, image coordinates, zoom anchor, pan limits");
}

static Surface sample() {
    Surface s;
    require(s.resize(740,400),"fixture");
    {
        using namespace js::ui;
        Graphics g(s.dc());
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        fill(g,s.bounds(),0xf7f9fc);
        label(g,box(32,22,550,38),L"Weekly overview",24,0x202837,true,Gdiplus::StringAlignmentNear);
        label(g,box(32,60,550,25),L"Daily activity   /   Last 7 days",15,0x69768c,false,Gdiplus::StringAlignmentNear);
        const int heights[]={134,94,162,145,200,124,157};
        const wchar_t *days[]={L"Mon",L"Tue",L"Wed",L"Thu",L"Fri",L"Sat",L"Sun"};
        for (int i=0; i<5; ++i) fill(g,box(34,118+54*i,672,1),0xdfe5ee);
        for (int i=0; i<7; ++i) {
            auto x=54+i*96;
            roundBox(g,box(x,334-heights[i],56,heights[i]),6,i==4 ? 0x3179e4 : 0xa0c5f9);
            label(g,box(x,345,56,24),days[i],14,0x495570);
        }
    }
    GdiFlush();
    return s;
}

static void penTests() {
    using namespace Gdiplus;
    Stroke corner{{{10,10},{90,10},{90,10},{90,80}},0xff5c69,4};
    require(corner.path.front().X==10 && corner.path.back().Y==80 &&
            corner.path.size()==10,"fixed endpoints, repeated sample ignored");
    require(corner.path[3].X==87 && corner.path[6].Y==13,"corner rounding limit");
    Stroke jitter{{{0,0},{2,2},{4,0},{6,-2},{8,0},{10,2},{12,0}},0xff5c69,3};
    // Recover the center bend from its cubic control and entry point.
    const auto &path=jitter.path;
    const float bendY=(3*path[10].Y-path[9].Y)/2;
    require(std::abs(bendY+0.5f)<0.01f && path.back().X==12 && path.back().Y==0,
            "second smoothing pass halves remaining jitter without delaying the tip");
    Surface samples;
    require(samples.resize(680,240),"pen preview");
    {
        Graphics g(samples.dc());
        g.Clear(Color(0xfff8fafc));
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        for (int row=0;row<2;++row) {
            const int y=row*120;
            require(g.SetSmoothingMode(row ? SmoothingModeAntiAlias8x8 : SmoothingModeAntiAlias)==Ok,
                    "stroke antialiasing");
            ui::label(g,box(8,y,96,120),row ? L"Smoothed" : L"Original",15,0x304359,true);
            auto paint=[&](const std::vector<PointF> &points,float width) {
                if (row) {
                    Stroke s{{},0xff5c69,width};
                    for (auto p:points) s.append(p);
                    drawStroke(g,s);
                } else {
                    Pen pen(Color(0xffff5c69),width);
                    pen.SetLineJoin(LineJoinRound);
                    pen.SetStartCap(LineCapRound);
                    pen.SetEndCap(LineCapRound);
                    g.DrawLines(&pen,points.data(),int(points.size()));
                }
            };
            std::vector<PointF> wave, circle;
            for (int i=0;i<122;++i)
                wave.emplace_back(125.f+2*i,y+60.f+std::round(22*std::sin(i*.094f))+(i%3-1));
            for (int i=0;i<=39;++i)
                circle.emplace_back(460.f+std::round(53*std::cos(i*.162f)),
                                     y+60.f+std::round(34*std::sin(i*.162f)));
            paint(wave,3);
            paint(circle,5);
            paint({{547,y+84.f},{644,y+32.f},{610,y+27.f},{644,y+32.f},{632,y+65.f}},5);
        }
    }
    GdiFlush();
    require((samples.pixels()[180*680+125]&0xffffff)==0xff5c69,"smoothed stroke pixel");
    std::puts("PASS  bounded curves, duplicate points, stroke antialiasing");
}

static void toolbarTests() {
    Editor e;
    e.resize(1024,680,96);
    e.add(pattern(40,30));
    require(e.hit({996,25}).action==Action::None && e.hit({145,25}).action==Action::New,
            "F1 badge within button and no menu at right");
    for (int y:{52,94}) {
        for (int x:{288,483}) require(e.hit({x,y}).action==Action::Size,"full wheel target");
        require(e.hit({850,y}).action==Action::Copy && e.hit({949,y}).action==Action::Save,
                "full-height export buttons");
    }
    require(e.hit({287,70}).action!=Action::Size && e.hit({484,70}).action!=Action::Size &&
            e.overCanvas({320,95}),"toolbar boundaries");
    Surface preview;
    require(preview.resize(1024,680),"width indicator test surface");
    for (int size:{1,8,20,40}) {
        e.wheel({288,52},(size-e.thickness())*WHEEL_DELTA,false);
        e.paint(preview.dc(),preview.bounds());
        GdiFlush();
        int white=0;
        for (int y=52;y<95;++y) for (int x=289;x<428;++x) {
            if (((preview.pixels()[y*1024+x]>>16)&255)>200) ++white;
        }
        const float area=3.14159f*size*size/4;
        std::printf("Pen %d px covers %d white pixels\n",size,white);
        require(white>0 && std::abs(white-area)<2*size+2,"indicator reflects pen diameter");
    }
    e.resize(1100,800,144);
    require(e.hit({372,78}).action==Action::Size && e.hit({621,142}).action==Action::Size &&
            e.hit({1040,78}).action==Action::Save && e.hit({1040,142}).action==Action::Save &&
            e.overCanvas({500,143}),"65 pixel high compact toolbar at 150 percent");
    std::puts("PASS  pen diameter, full width area, button height and F1 label hit testing");
}

static void tabFeedbackTests() {
    for (int dpi:{96,144}) {
        Editor e;
        const int w=dpi==96 ? 1024 : 1100;
        auto d=[&](int n){return MulDiv(n,dpi,96);};
        e.resize(w,680,dpi);
        e.add(pattern(40,30));
        e.add(pattern(40,30));
        Surface surface;
        require(surface.resize(w,680),"tab test buffer");
        auto paint=[&] {
            e.paint(surface.dc(),surface.bounds());
            GdiFlush();
        };
        auto pixel=[&](int x,int y){return surface.pixels()[y*w+x]&0xffffffu;};
        const int bottom=d(52)-1;
        const int copyX=w-dpi*180/96;
        const int y=d(72);
        for (bool hot:{false,true}) {
            e.hover(hot ? Target{Action::New} : Target{});
            paint();
            for (int x:{d(10)+1,d(158)-2})
                for (int row:{d(10)+1,d(42)-2})
                    require(pixel(x,row)==(hot ? 0x2a5549u : ui::tint),"square New snip corners");
        }
        e.hover({});
        paint();
        auto accentAt=[&](int x,int y) {return ((pixel(x,y)>>8)&255)>140;};
        require(accentAt(d(332)+d(3),d(10)+d(3)) &&
                accentAt(d(492)-d(3)-1,d(10)+d(3)) &&
                !accentAt(d(332),d(10)) && !accentAt(d(492)-1,d(10)),
                "active accent follows both rounded corners");
        require(pixel(d(180),bottom)!=ui::tabs && pixel(d(180),bottom)!=ui::panel,
                "inactive tab visible to its base");
        require(pixel(d(350),bottom)==ui::panel && pixel(d(350),bottom+1)==ui::panel,
                "active tab connects to toolbar");
        require(e.hit({d(180),bottom})==Target{Action::Tab,0},"connected base clickable");
        const auto normal=pixel(copyX,y);
        e.notice(Notice::Copied);
        paint();
        require(pixel(copyX,y)!=normal && e.hit({copyX,y}).action==Action::Copy,
                "copy confirmation on same clickable button");
        e.notice(Notice::None);
        paint();
        require(pixel(copyX,y)==normal,"copy confirmation expires");
        const int saveX=w-d(23);
        const auto initial=pixel(saveX,y);
        e.notice(Notice::Saved);
        paint();
        require(pixel(saveX,y)!=initial && e.hit({saveX,y}).action==Action::Save,
                "save button confirms export without a status bar");
        e.notice(Notice::Copied);
        e.change(e.hit({d(180),bottom}));
        paint();
        require(pixel(copyX,y)==normal && pixel(d(180),bottom)==ui::panel,
                "switching tabs clears feedback and moves connected base");
    }
    std::puts("PASS  copy feedback, tab fill, connected bases and tab switching");
}

static void titleAndCanvasTests() {
    for (int dpi:{96,120,144,192}) {
        Editor e;
        auto d=[&](int n) {return MulDiv(n,dpi,96);};
        const int w=d(980), h=d(600), title=d(30);
        e.resize(w,h,dpi,title);
        require(e.titleDetails().empty(),"no resolution for empty editor");
        e.add(pattern(80,40));
        e.add(pattern(2020,1020));
        require(!e.overTabs({d(215),title-1}) && e.hit({d(195),title+d(20)}).action==Action::Tab,
                "title and tabs do not overlap");
        require(e.current()->view.scale<1 && e.titleDetails()==L"2020 \u00d7 1020 px  \u00b7  JPEG","original size at fit");
        e.change({Action::ToggleFormat});
        require(e.titleDetails()==L"2020 \u00d7 1020 px  \u00b7  PNG","title follows format");
        e.change({Action::Actual});
        auto &view=e.current()->view;
        require(view.scale==1 && !view.fit && view.image.Width==2020 && view.image.Height==1020,
                "native pixels for large snip");
        require(e.beginDrag({w/2,h/2},true),"pan zoomed snip");
        e.move({w/2+23,h/2+21});
        e.endDrag(true);
        e.change({Action::ZoomIn});
        require(view.panX!=0 && view.scale>1,"zoomed and panned");
        e.change({Action::Actual});
        require(view.scale==1 && !view.panX && !view.panY && !e.enabled(Action::Undo),
                "actual size resets pan without pen marks");
        e.change({Action::Previous});
        require(e.titleDetails()==L"80 \u00d7 40 px  \u00b7  PNG","title follows tab switch");
        Surface surface;
        require(surface.resize(w,h),"title test buffer");
        e.paint(surface.dc(),surface.bounds());
        GdiFlush();
        auto brightest=[&](int from,int to) {
            int peak=0;
            for (int y=0;y<title;++y)
                for (int x=d(from);x<d(to);++x)
                    peak=std::max(peak,int((surface.pixels()[y*w+x]>>8)&255));
            return peak;
        };
        const auto grey=brightest(70,200);
        require(grey>100 && grey<brightest(28,66),"dimensions dimmer than title");
        const auto image=e.current()->view.image;
        const int left=int(image.X), top=int(image.Y);
        const int right=left+int(image.Width), bottom=top+int(image.Height);
        auto canvasAt=[&](int x,int y) { return (surface.pixels()[y*w+x]&0xffffffu)==ui::canvas; };
        for (int x=left-1;x<=right;++x)
            require(canvasAt(x,top-1) && canvasAt(x,bottom),"no horizontal snip border");
        for (int y=top;y<bottom;++y)
            require(canvasAt(left-1,y) && canvasAt(right,y),"no vertical snip border");
        for (int x=0;x<w;++x)
            require(e.overCanvas({x,h-1}) && e.hit({x,h-d(20)}).action==Action::None &&
                    (surface.pixels()[(h-1)*w+x]&0xffffffu)==ui::canvas,"canvas extends to bottom");
        e.remove(0);
        e.remove(0);
        require(e.titleDetails().empty(),"last tab clears dimensions");
    }
    std::puts("PASS  title resolution, full-height canvas and native zoom reset at 100-200% DPI");
}

static void formatTests() {
    for (int dpi:{96,120,144,192}) for (int logicalWidth:{740,1024}) {
        Editor e;
        auto d=[&](int v){return MulDiv(v,dpi,96);};
        int w=d(logicalWidth), h=d(500), y=d(26);
        int mid=w-d(21)-d(logicalWidth<875 ? 84 : 103);
        e.resize(w,h,dpi);
        require(e.enabled(Action::ToggleFormat) && e.format()==SaveFormat::Jpeg,"JPEG initially selected");
        for (int i=0;i<12;++i) e.add(pattern(4,4));
        const auto left=e.hit({mid-d(47),y}), right=e.hit({mid+d(47),y}), toggle=e.hit({mid,y});
        require(left.action==Action::Jpeg && right.action==Action::Png && toggle.action==Action::ToggleFormat,
                "both labels and switch stay clickable with tab overflow");
        require(e.hit({mid-d(99),y}).action==Action::Next && e.hit({mid-d(131),y}).action==Action::Previous,
                "tab arrows before format selector");
        Surface surface;
        require(surface.resize(w,h),"format buffer");
        auto check=[&](SaveFormat expected) {
            require(e.format()==expected && e.active()==11,"format changes keep active tab");
            e.paint(surface.dc(),surface.bounds());
            GdiFlush();
            auto mint=[&](int x,int row) {
                auto p=surface.pixels()[row*w+x];
                return ((p>>8)&255)>190 && ((p>>16)&255)<140;
            };
            for (int side:{-1,1}) {
                bool selected=(side<0)==(expected==SaveFormat::Jpeg);
                require(mint(mid+side*d(11),y)==selected,"toggle thumb matches format");
                bool lit=false;
                for (int x=d(23);x<d(74);++x) for (int row=d(16);row<d(36);++row)
                    lit|=mint(mid+side*x,row);
                require(lit==selected,"only selected format label is mint");
            }
        };
        check(SaveFormat::Jpeg);
        e.change(toggle); check(SaveFormat::Png);
        e.change(toggle); check(SaveFormat::Jpeg);
        e.change(right); e.change(right); check(SaveFormat::Png);
        e.change(left); check(SaveFormat::Jpeg);
    }
    std::puts("PASS  bidirectional format switch, label highlights and tab overflow");
}

static void editorTests() {
    Editor e;
    e.resize(1024,680,96);
    require(!e.enabled(Action::Save) && e.enabled(Action::New),"empty state");
    e.add(pattern(12,16));
    e.add(pattern(8,9));
    e.add(sample());
    require(e.active()==2 && e.count()==3 && e.anyDirty(),"new tab active");
    require(e.hit({850,76}).action==Action::Copy && e.hit({949,78}).action==Action::Save,"export controls");
    require(e.beginDrag({390,83},false),"pen size drag");
    e.move({320,83});
    e.endDrag(true);
    require(e.thickness()==5,"width after slider drag");
    auto r=e.current()->view.image;
    auto p=[&](int x,int y){return POINT{LONG(r.X+x),LONG(r.Y+y)};};
    require(e.beginDrag(p(520,121),false),"start ink");
    for (int i=0; i<=66; ++i) {
        float t=float(i)*0.1f-0.71f;
        e.move(p(466+int(66*std::cos(t)),137+int(39*std::sin(t))));
    }
    e.endDrag(true);
    e.change({Action::Previous});
    require(e.active()==1 && !e.enabled(Action::Undo),"tab isolation");
    e.change({Action::Next});
    require(e.enabled(Action::Undo),"retained history");
    Surface preview;
    require(preview.resize(1024,680),"editor buffer");
    e.paint(preview.dc(),preview.bounds());
    require(e.wheel({320,83},60,false)==Action::None && e.thickness()==5,"high resolution wheel");
    require(e.wheel({320,83},60,false)==Action::Size && e.thickness()==6,"wheel over slider");
    e.wheel({449,83},240,false);
    require(e.thickness()==8 && e.current()->view.scale==1,"wheel over readout only adjusts width");
    const auto flash=e.widthFeedback(1);
    e.paint(preview.dc(),flash);
    e.paint(preview.dc(),e.widthFeedback(0));
    e.wheel({449,83},12000,false);
    require(e.thickness()==40,"maximum width");
    e.wheel({449,83},-12000,false);
    require(e.thickness()==1,"minimum width");
    e.wheel({449,83},480,false);
    require(e.wheel(p(370,200),120,false)==Action::ZoomIn &&
            e.current()->view.scale>1 && e.thickness()==5,"unmodified wheel zoom");
    require(e.wheel(p(370,200),-120,false)==Action::ZoomOut &&
            std::abs(e.current()->view.scale-1)<0.001,"reverse wheel zoom");
    require(e.wheel({10,220},120,false)==Action::None,"empty margin ignores plain wheel");
    e.wheel({195,25},120,false);
    require(e.active()==1,"wheel over tabs still switches");
    e.wheel({195,25},-120,false);
    require(e.active()==2,"wheel over tabs returns");
    e.change({Action::Undo});
    require(e.beginDrag(p(77,65),false),"begin cancelled ink");
    e.endDrag(false);
    require(e.enabled(Action::Redo),"cancelled stroke keeps redo");
    e.change({Action::Redo});
    e.change({Action::ZoomIn});
    require(e.current()->flatten().w()==740 && e.current()->view.scale>1,"zoom independent of export");
    e.remove(0);
    require(e.active()==1 && e.current()->id==3,"remove inactive tab");
    for (int i=0;i<24;++i) e.add(pattern(4,4));
    e.change({Action::Next});
    require(e.active()==0,"tab wrap forward");
    e.change({Action::Previous});
    require(e.active()==e.count()-1,"tab wrap backward");
    e.resize(1100,800,144);
    require(e.hit({15,15}).action==Action::New && e.hit({14,15}).action==Action::None &&
            e.hit({15,63}).action==Action::None && e.hit({15,78}).action==Action::None &&
            e.hit({251,35}).action==Action::None && e.hit({252,35}).action==Action::Tab,
            "150 percent spacing and tab hit bounds");
    e.wheel({478,124},120,false);
    require(e.thickness()==6,"compact width wheel zone");
    require(preview.resize(1100,800),"DPI preview");
    e.paint(preview.dc(),preview.bounds());
    while(e.current()) e.remove(e.active());
    require(e.count()==0 && !e.anyDirty(),"close all");
    std::puts("PASS  editor input, tabs and overflow, undo isolation, DPI, full-resolution export");
}

int main() {
    ULONG_PTR token=0;
    Gdiplus::GdiplusStartupInput in;
    if (Gdiplus::GdiplusStartup(&token,&in,nullptr)!=Gdiplus::Ok) return 1;
    int code=0;
    try {
        captureTests();
        selectionPreviewTests();
        exportTests();
        viewTests();
        penTests();
        toolbarTests();
        tabFeedbackTests();
        titleAndCanvasTests();
        formatTests();
        editorTests();
    } catch (const std::exception &ex) {
        std::fprintf(stderr,"FAIL  %s\n",ex.what());
        code=1;
    }
    Gdiplus::GdiplusShutdown(token);
    return code;
}
