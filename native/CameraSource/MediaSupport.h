#pragma once
#include "../Common.h"
#include <wrl.h>
#include <ks.h>
#include <ksmedia.h>
#include <ksproxy.h>
#include <propvarutil.h>
using namespace Microsoft::WRL;
using Classic = RuntimeClassFlags<ClassicCom>;

inline HRESULT makeType(int w, int h, int fps, bool nv12, IMFMediaType** value) {
    ComPtr<IMFMediaType> type; LC_TRY(MFCreateMediaType(&type));
    LC_TRY(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    LC_TRY(type->SetGUID(MF_MT_SUBTYPE,nv12 ? MFVideoFormat_NV12 : MFVideoFormat_RGB32));
    LC_TRY(MFSetAttributeSize(type.Get(),MF_MT_FRAME_SIZE,w,h));
    LC_TRY(MFSetAttributeRatio(type.Get(),MF_MT_FRAME_RATE,fps,1));
    LC_TRY(MFSetAttributeRatio(type.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1));
    LC_TRY(type->SetUINT32(MF_MT_DEFAULT_STRIDE, w*(nv12 ? 1 : 4)));
    LC_TRY(type->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive));
    LC_TRY(type->SetUINT32(MF_MT_FIXED_SIZE_SAMPLES,TRUE));
    LC_TRY(type->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT,TRUE));
    LC_TRY(type->SetUINT32(MF_MT_SAMPLE_SIZE, nv12 ? w*h*3/2 : w*h*4));
    if (nv12) {
        LC_TRY(type->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT601));
        LC_TRY(type->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235));
    }
    return type.CopyTo(value);
}

// EventQueue remains alive until the COM object is released. Shutdown wakes pending GetEvent calls.
#define EVENT_METHODS \
    STDMETHODIMP BeginGetEvent(IMFAsyncCallback* cb, IUnknown* state) override { return events_->BeginGetEvent(cb,state); } \
    STDMETHODIMP EndGetEvent(IMFAsyncResult* r, IMFMediaEvent** ev) override { return events_->EndGetEvent(r,ev); } \
    STDMETHODIMP GetEvent(DWORD flags, IMFMediaEvent** ev) override { return events_->GetEvent(flags,ev); } \
    STDMETHODIMP QueueEvent(MediaEventType t, REFGUID g, HRESULT hr, const PROPVARIANT* val) override { return events_->QueueEventParamVar(t,g,hr,val); }

#define KS_METHODS \
    STDMETHODIMP_(NTSTATUS) KsProperty(PKSPROPERTY,ULONG,void*,ULONG,ULONG* bytes) override { if(bytes)*bytes=0; return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND); } \
    STDMETHODIMP_(NTSTATUS) KsMethod(PKSMETHOD,ULONG,void*,ULONG,ULONG* bytes) override { if(bytes)*bytes=0; return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND); } \
    STDMETHODIMP_(NTSTATUS) KsEvent(PKSEVENT,ULONG,void*,ULONG,ULONG* bytes) override { if(bytes)*bytes=0; return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND); }

inline void convertNv12(const uint32_t* input,int w,int h,BYTE* yPlane,BYTE* uvPlane,int pitch) {
    for (int y=0;y<h;y+=2) for (int x=0;x<w;x+=2) {
        int rs=0, gs=0, bs=0;
        for(int dy=0;dy<2;++dy) for(int dx=0;dx<2;++dx) {
            uint32_t rgb=input[(y+dy)*w+x+dx];
            int b=rgb&255, g=(rgb>>8)&255, r=(rgb>>16)&255;
            yPlane[(y+dy)*pitch+x+dx]=BYTE(((66*r+129*g+25*b+128)>>8)+16);
            rs+=r; gs+=g; bs+=b;
        }
        uvPlane[y/2*pitch+x]=BYTE(((-38*rs-74*gs+112*bs+512)>>10)+128);
        uvPlane[y/2*pitch+x+1]=BYTE(((112*rs-94*gs-18*bs+512)>>10)+128);
    }
}
