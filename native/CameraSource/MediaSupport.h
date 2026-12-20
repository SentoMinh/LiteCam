#pragma once
#include "../Common.h"
#include <emmintrin.h>
#include <xmmintrin.h>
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

inline void convertNv12Scalar(const uint32_t* input,int w,int h,BYTE* yPlane,BYTE* uvPlane,int pitch) {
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

// SSE2 BGRA -> NV12 (BT.601 limited range). Processes 4x2 pixels per iteration and writes
// the same bytes as convertNv12Scalar. Used by the Frame Server-facing media source when a
// consumer negotiates NV12; RGB32 consumers skip this conversion entirely.
inline void convertNv12(const uint32_t* input,int w,int h,BYTE* yPlane,BYTE* uvPlane,int pitch) {
    if (w < 4 || (w & 3) || (h & 1)) { convertNv12Scalar(input,w,h,yPlane,uvPlane,pitch); return; }
    const __m128i zero=_mm_setzero_si128();
    const __m128i weights=_mm_setr_epi16(25,129,66,0,25,129,66,0);
    const __m128i round=_mm_set1_epi32(128);
    const __m128i bias=_mm_set1_epi32(16);
    const __m128i byteMask=_mm_set1_epi32(0xff);
    auto luma4=[&](__m128i pixels)->uint32_t {
        __m128i p0=_mm_madd_epi16(_mm_unpacklo_epi8(pixels,zero),weights);
        __m128i p1=_mm_madd_epi16(_mm_unpackhi_epi8(pixels,zero),weights);
        __m128i s0=_mm_add_epi32(p0,_mm_shuffle_epi32(p0,_MM_SHUFFLE(2,3,0,1)));
        __m128i s1=_mm_add_epi32(p1,_mm_shuffle_epi32(p1,_MM_SHUFFLE(2,3,0,1)));
        s0=_mm_add_epi32(_mm_srai_epi32(_mm_add_epi32(s0,round),8),bias);
        s1=_mm_add_epi32(_mm_srai_epi32(_mm_add_epi32(s1,round),8),bias);
        __m128i t=_mm_castps_si128(_mm_shuffle_ps(_mm_castsi128_ps(s0),_mm_castsi128_ps(s1),_MM_SHUFFLE(2,0,2,0)));
        __m128i p16=_mm_packs_epi32(t,t);
        return static_cast<uint32_t>(_mm_cvtsi128_si32(_mm_packus_epi16(p16,p16)));
    };
    for (int y=0;y<h;y+=2) {
        const uint32_t* row0=input+size_t(y)*w;
        const uint32_t* row1=row0+w;
        BYTE* outY0=yPlane+size_t(y)*pitch;
        BYTE* outY1=outY0+pitch;
        BYTE* outUV=uvPlane+size_t(y/2)*pitch;
        for (int x=0;x<w;x+=4) {
            const __m128i v0=_mm_loadu_si128(reinterpret_cast<const __m128i*>(row0+x));
            const __m128i v1=_mm_loadu_si128(reinterpret_cast<const __m128i*>(row1+x));
            const uint32_t ya=luma4(v0), yb=luma4(v1);
            std::memcpy(outY0+x,&ya,4);
            std::memcpy(outY1+x,&yb,4);
            __m128i bs=_mm_add_epi32(_mm_and_si128(v0,byteMask),_mm_and_si128(v1,byteMask));
            __m128i gs=_mm_add_epi32(_mm_and_si128(_mm_srli_epi32(v0,8),byteMask),_mm_and_si128(_mm_srli_epi32(v1,8),byteMask));
            __m128i rs=_mm_add_epi32(_mm_and_si128(_mm_srli_epi32(v0,16),byteMask),_mm_and_si128(_mm_srli_epi32(v1,16),byteMask));
            bs=_mm_add_epi32(bs,_mm_shuffle_epi32(bs,_MM_SHUFFLE(2,3,0,1)));
            gs=_mm_add_epi32(gs,_mm_shuffle_epi32(gs,_MM_SHUFFLE(2,3,0,1)));
            rs=_mm_add_epi32(rs,_mm_shuffle_epi32(rs,_MM_SHUFFLE(2,3,0,1)));
            alignas(16) int32_t bsum[4], gsum[4], rsum[4];
            _mm_store_si128(reinterpret_cast<__m128i*>(bsum),bs);
            _mm_store_si128(reinterpret_cast<__m128i*>(gsum),gs);
            _mm_store_si128(reinterpret_cast<__m128i*>(rsum),rs);
            BYTE u0=BYTE(((-38*rsum[0]-74*gsum[0]+112*bsum[0]+512)>>10)+128);
            BYTE vv0=BYTE(((112*rsum[0]-94*gsum[0]-18*bsum[0]+512)>>10)+128);
            BYTE u1=BYTE(((-38*rsum[2]-74*gsum[2]+112*bsum[2]+512)>>10)+128);
            BYTE vv1=BYTE(((112*rsum[2]-94*gsum[2]-18*bsum[2]+512)>>10)+128);
            const uint32_t uv=uint32_t(u0)|(uint32_t(vv0)<<8)|(uint32_t(u1)<<16)|(uint32_t(vv1)<<24);
            std::memcpy(outUV+x,&uv,4);
        }
    }
}
