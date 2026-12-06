#pragma once
#include <windows.h>
#include <wtypes.h>
#include <gdiplus.h>
#include <cwchar>
#include <filesystem>
#include <set>
#include <stdexcept>
#include <vector>

namespace hiface_demo {
namespace window_snapshot_detail {
// Print each owned child with an isolated DC and its real window coordinates.
// Some compatibility hosts leak native-control clipping through PRF_CHILDREN.
inline void children(HWND root, HWND parent, HDC dc) {
    const int outer=SaveDC(dc);
    SetViewportOrgEx(dc,0,0,nullptr);
    RECT client{};GetClientRect(parent,&client);
    MapWindowPoints(parent,root,reinterpret_cast<POINT*>(&client),2);
    IntersectClipRect(dc,client.left,client.top,client.right,client.bottom);
    std::vector<HWND> controls;
    for(auto item=GetWindow(parent,GW_CHILD);item;item=GetWindow(item,GW_HWNDNEXT))controls.push_back(item);
    for(auto it=controls.rbegin();it!=controls.rend();++it){
        const auto item=*it;DWORD process=0;GetWindowThreadProcessId(item,&process);
        if(process!=GetCurrentProcessId()||!IsWindowVisible(item))continue;
        RECT bounds{};GetWindowRect(item,&bounds);
        MapWindowPoints(nullptr,root,reinterpret_cast<POINT*>(&bounds),2);
        const int saved=SaveDC(dc);
        IntersectClipRect(dc,bounds.left,bounds.top,bounds.right,bounds.bottom);
        SetViewportOrgEx(dc,bounds.left,bounds.top,nullptr);
        SendMessageW(item,WM_PRINT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT|PRF_NONCLIENT|PRF_ERASEBKGND);
        RestoreDC(dc,saved);
        children(root,item,dc);
    }
    RestoreDC(dc,outer);
}
}
// Export this process's visible client using its normal Windows print handlers.
// The desktop and other applications are never read.
inline void saveWindowSnapshot(HWND window,const std::filesystem::path& output,int minimum_width=640,int minimum_height=400) {
    DWORD process=0;GetWindowThreadProcessId(window,&process);
    if(process!=GetCurrentProcessId()||!IsWindowVisible(window)||std::filesystem::exists(output))
        throw std::runtime_error("Use a visible owned window and a new screenshot path");
    RECT client{};GetClientRect(window,&client);
    if(client.right<minimum_width||client.bottom<minimum_height)throw std::runtime_error("Screenshot window is too small");
    const auto dc=CreateCompatibleDC(nullptr);
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=client.right;info.bmiHeader.biHeight=-client.bottom;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* pixels=nullptr;
    const auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!dc||!bitmap||!pixels){if(bitmap)DeleteObject(bitmap);if(dc)DeleteDC(dc);throw std::runtime_error("Cannot create screenshot surface");}
    const auto previous=SelectObject(dc,bitmap);
    SendMessageW(window,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT|PRF_ERASEBKGND);
    window_snapshot_detail::children(window,window,dc);
    GdiFlush();
    auto* bytes=static_cast<BYTE*>(pixels);
    for(size_t i=0;i<size_t(client.right)*client.bottom;++i)bytes[i*4+3]=255;
    SelectObject(dc,previous);DeleteDC(dc);
    Gdiplus::Status saved=Gdiplus::GenericError;
    bool complete=false;
    {
        Gdiplus::Bitmap image(bitmap,nullptr);
        std::set<Gdiplus::ARGB> samples;
        for(int y=0;y<client.bottom;y+=24)for(int x=0;x<client.right;x+=24){
            Gdiplus::Color pixel;image.GetPixel(x,y,&pixel);samples.insert(pixel.GetValue());
        }
        complete=samples.size()>5;
        UINT count=0,size=0;
        if(complete&&Gdiplus::GetImageEncodersSize(&count,&size)==Gdiplus::Ok&&size){
            std::vector<BYTE> storage(size);
            auto* codecs=reinterpret_cast<Gdiplus::ImageCodecInfo*>(storage.data());
            if(Gdiplus::GetImageEncoders(count,size,codecs)==Gdiplus::Ok)
                for(UINT i=0;i<count;++i)if(std::wcscmp(codecs[i].MimeType,L"image/png")==0){
                    saved=image.Save(output.c_str(),&codecs[i].Clsid,nullptr);break;
                }
        }
    }
    DeleteObject(bitmap);
    if(!complete)throw std::runtime_error("Refusing a blank screenshot");
    if(saved!=Gdiplus::Ok)throw std::runtime_error("Cannot encode the screenshot");
}
}
