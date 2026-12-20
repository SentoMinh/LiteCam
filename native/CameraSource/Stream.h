#pragma once
#include "MediaSupport.h"
#include "../FrameChannel.h"
#include "../Transform.h"
#include <condition_variable>
#include <thread>
#include <chrono>
#include <utility>

class CameraStream final : public RuntimeClass<Classic,ChainInterfaces<IMFMediaStream2,IMFMediaStream,IMFMediaEventGenerator>,IKsControl> {
    IMFMediaSource* parent_ = nullptr; // non-owning: the source owns this stream; avoids a cycle
    ComPtr<IMFStreamDescriptor> descriptor_;
    ComPtr<IMFMediaEventQueue> events_;
    ComPtr<IMFVideoSampleAllocator> allocator_;
    ComPtr<IUnknown> manager_;
    std::mutex mutex_;
    std::mutex op_; // serialises start/stop so worker_/allocator_ are not joined twice
    std::condition_variable changed_;
    std::thread worker_;
    std::array<ComPtr<IUnknown>,16> tokens_;
    size_t read_ = 0, pending_ = 0;
    MF_STREAM_STATE state_ = MF_STREAM_STATE_STOPPED;
    bool shutdown_ = false, nv12_ = false, ownsAllocator_ = false, initialized_ = false;
    int w_ = 640, h_ = 480, fps_ = 30;
    FrameChannel channel_;
    std::vector<uint32_t> fitted_;

    HRESULT deliver(IUnknown* token) {
        ComPtr<IMFSample> sample;
        HRESULT hr;
        // A consumer may briefly retain the entire shared allocator pool.
        do {
            hr = allocator_->AllocateSample(&sample);
            if (hr == MF_E_SAMPLEALLOCATOR_EMPTY) {
                std::unique_lock lock(mutex_);
                if (changed_.wait_for(lock,std::chrono::milliseconds(2),[&]{return state_!=MF_STREAM_STATE_RUNNING;})) return S_FALSE;
            }
        } while (hr == MF_E_SAMPLEALLOCATOR_EMPTY);
        LC_TRY(hr);
        ComPtr<IMFMediaBuffer> buffer;
        LC_TRY(sample->GetBufferByIndex(0,&buffer));
        ComPtr<IMF2DBuffer2> twoD;
        BYTE *line=nullptr, *begin=nullptr;
        LONG pitch=0; DWORD span=0;
        const int row = w_*(nv12_?1:4);
        const int lines = nv12_ ? h_*3/2 : h_;
        bool locked2D=false;
        if (SUCCEEDED(buffer.As(&twoD))) {
            LC_TRY(twoD->Lock2DSize(MF2DBuffer_LockFlags_Write,&line,&pitch,&begin,&span));
            locked2D=true;
        } else {
            LC_TRY(buffer->Lock(&begin,&span,nullptr));
            line=begin; pitch=row;
        }
        auto unlock=[&](){ if(locked2D) twoD->Unlock2D(); else buffer->Unlock(); };
        auto offset = line-begin;
        auto last = offset+ptrdiff_t(lines-1)*pitch;
        if ((nv12_ && pitch<0) || std::abs(static_cast<long long>(pitch))<row ||
            std::min(offset,last)<0 || std::max(offset,last)+row>span) {
            unlock();
            return MF_E_BUFFERTOOSMALL;
        }
        auto fillBlack=[&](){
            if (nv12_) {
                for (int y=0;y<h_;++y) std::memset(line+ptrdiff_t(y)*pitch,16,size_t(w_));
                for (int y=0;y<h_/2;++y) std::memset(line+ptrdiff_t(h_+y)*pitch,128,size_t(w_));
            } else {
                for (int y=0;y<h_;++y) std::fill_n(reinterpret_cast<uint32_t*>(line+ptrdiff_t(y)*pitch),w_,0xff000000u);
            }
        };
        auto writePixels=[&](const uint32_t* pixels){
            if (nv12_) convertNv12(pixels,w_,h_,line,line+ptrdiff_t(pitch)*h_,pitch);
            else for (int y=0;y<h_;++y) std::memcpy(line+ptrdiff_t(y)*pitch,pixels+size_t(y)*w_,size_t(row));
        };
        // Read the published slot directly (no intermediate full-frame copy). The sequence
        // check inside consume retries if the producer wrapped around during conversion.
        const bool have = channel_.consume([&](const uint32_t* pixels, int sw, int sh) {
            if (sw != w_ || sh != h_) {
                if (FAILED(fitFrame(reinterpret_cast<const BYTE*>(pixels),sw,sh,sw*4,false,0,false,fitted_.data(),w_,h_))) {
                    fillBlack();
                    return;
                }
                pixels=fitted_.data();
            }
            writePixels(pixels);
        });
        if (!have) fillBlack();
        unlock();
        LC_TRY(buffer->SetCurrentLength(row*lines));
        LC_TRY(sample->SetSampleTime(MFGetSystemTime()));
        LC_TRY(sample->SetSampleDuration(10000000/fps_));
        if (token) LC_TRY(sample->SetUnknown(MFSampleExtension_Token,token));
        std::lock_guard lock(mutex_);
        if (state_ != MF_STREAM_STATE_RUNNING) return S_FALSE;
        return events_->QueueEventParamUnk(MEMediaSample,GUID_NULL,S_OK,sample.Get());
    }
    void run() {
        HRESULT com = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        using namespace std::chrono;
        auto due=steady_clock::now();
        for (;;) {
            ComPtr<IUnknown> token;
            {
                std::unique_lock lock(mutex_);
                changed_.wait(lock,[&]{return state_!=MF_STREAM_STATE_RUNNING || pending_;});
                if (state_!=MF_STREAM_STATE_RUNNING) break;
                if (changed_.wait_until(lock,due,[&]{return state_!=MF_STREAM_STATE_RUNNING;})) break;
                token=std::move(tokens_[read_]); read_=(read_+1)%tokens_.size(); --pending_;
            }
            auto at=steady_clock::now();
            HRESULT hr=deliver(token.Get());
            if (FAILED(hr)) {
                events_->QueueEventParamVar(MEError,GUID_NULL,hr,nullptr);
                std::lock_guard lock(mutex_);
                if(state_==MF_STREAM_STATE_RUNNING){state_=MF_STREAM_STATE_STOPPED;changed_.notify_all();}
                break;
            }
            due=std::max(due+nanoseconds(1000000000/fps_),at);
        }
        if (SUCCEEDED(com)) CoUninitialize();
    }
public:
    ComPtr<IMFAttributes> attrs;
    HRESULT initialize(IMFMediaSource* parent,const std::filesystem::path& directory) {
        LC_TRY(MFCreateEventQueue(&events_));
        LC_TRY(MFCreateAttributes(&attrs,4));
        LC_TRY(attrs->SetGUID(MF_DEVICESTREAM_STREAM_CATEGORY,PINNAME_VIDEO_CAPTURE));
        LC_TRY(attrs->SetUINT32(MF_DEVICESTREAM_STREAM_ID,0));
        LC_TRY(attrs->SetUINT32(MF_DEVICESTREAM_FRAMESERVER_SHARED,1));
        LC_TRY(attrs->SetUINT32(MF_DEVICESTREAM_ATTRIBUTE_FRAMESOURCE_TYPES,MFFrameSourceTypes_Color));
        LC_TRY(channel_.open(directory,false));
        channel_.profile(w_,h_,fps_);
        // The active producer profile comes first. Cached clients may request another profile.
        std::array<ComPtr<IMFMediaType>,24> types; size_t i=0;
        std::array<std::pair<int,int>,5> candidates{{{w_,h_},{640,480},{1280,720},{1920,1080},{3840,2160}}};
        std::array<std::pair<int,int>,4> profiles{}; size_t unique=0;
        for(auto candidate : candidates){
            bool duplicate=false;
            for(size_t q=0;q<unique;++q)if(profiles[q]==candidate)duplicate=true;
            if(!duplicate)profiles[unique++]=candidate;
        }
        std::array<int,3> rates{}; size_t rateCount=0; rates[rateCount++]=fps_;
        for(int rate : {15,30,60})if(rate!=fps_)rates[rateCount++]=rate;
        for(size_t p=0;p<unique;++p) for(size_t r=0;r<rateCount;++r) for(bool nv : {false,true})
            LC_TRY(makeType(profiles[p].first,profiles[p].second,rates[r],nv,&types[i++]));
        IMFMediaType* list[24];
        for(i=0;i<types.size();++i) list[i]=types[i].Get();
        LC_TRY(MFCreateStreamDescriptor(0,24,list,&descriptor_));
        LC_TRY(descriptor_->SetGUID(MF_DEVICESTREAM_STREAM_CATEGORY,PINNAME_VIDEO_CAPTURE));
        LC_TRY(descriptor_->SetUINT32(MF_DEVICESTREAM_STREAM_ID,0));
        LC_TRY(descriptor_->SetUINT32(MF_DEVICESTREAM_FRAMESERVER_SHARED,1));
        LC_TRY(descriptor_->SetUINT32(MF_DEVICESTREAM_ATTRIBUTE_FRAMESOURCE_TYPES,MFFrameSourceTypes_Color));
        ComPtr<IMFMediaTypeHandler> handler; LC_TRY(descriptor_->GetMediaTypeHandler(&handler));
        LC_TRY(handler->SetCurrentMediaType(list[0]));
        parent_=parent;
        return S_OK;
    }
    HRESULT setAllocator(IUnknown* p) {
        std::lock_guard lock(mutex_);
        if (!p) return E_POINTER;
        if (state_!=MF_STREAM_STATE_STOPPED) return MF_E_INVALIDREQUEST;
        LC_TRY(p->QueryInterface(IID_PPV_ARGS(allocator_.ReleaseAndGetAddressOf())));
        ownsAllocator_=false;
        return manager_ ? allocator_->SetDirectXManager(manager_.Get()) : S_OK;
    }
    HRESULT setManager(IUnknown* p) {
        std::lock_guard lock(mutex_);
        if (state_!=MF_STREAM_STATE_STOPPED) return MF_E_INVALIDREQUEST;
        manager_=p;
        return allocator_ ? allocator_->SetDirectXManager(p) : S_OK;
    }
    HRESULT start(IMFMediaType* type) {
        std::lock_guard opLock(op_);
        std::unique_lock<std::mutex> lock(mutex_);
        if (shutdown_) return MF_E_SHUTDOWN;
        if (state_==MF_STREAM_STATE_RUNNING) return S_OK;
        if (worker_.joinable()) {
            // The worker exited after MEError. Join it outside the lock before reusing
            // the stream; it no longer touches shared state after setting STOPPED.
            lock.unlock(); worker_.join(); lock.lock();
            if (shutdown_) return MF_E_SHUTDOWN;
            if (initialized_) {
                initialized_=false;
                allocator_->UninitializeSampleAllocator();
                if (ownsAllocator_) { allocator_.Reset(); ownsAllocator_=false; }
            }
        }
        // Frame Server supplies an allocator through IMFSampleAllocatorControl. A direct
        // consumer (SourceReader, tests) does not, so fall back to a private allocator.
        if (!allocator_) {
            LC_TRY(MFCreateVideoSampleAllocatorEx(IID_PPV_ARGS(&allocator_)));
            ownsAllocator_=true;
            if (manager_ && FAILED(allocator_->SetDirectXManager(manager_.Get()))) return E_FAIL;
        }
        ComPtr<IMFMediaTypeHandler> handler; LC_TRY(descriptor_->GetMediaTypeHandler(&handler));
        ComPtr<IMFMediaType> selected=type;
        if (!selected) LC_TRY(handler->GetCurrentMediaType(&selected));
        UINT32 w,h,n,d; GUID format;
        LC_TRY(MFGetAttributeSize(selected.Get(),MF_MT_FRAME_SIZE,&w,&h));
        LC_TRY(MFGetAttributeRatio(selected.Get(),MF_MT_FRAME_RATE,&n,&d));
        LC_TRY(selected->GetGUID(MF_MT_SUBTYPE,&format));
        if(d!=1 || !validProfile(w,h,n) || (format!=MFVideoFormat_RGB32 && format!=MFVideoFormat_NV12)) return MF_E_INVALIDMEDIATYPE;
        w_=w;h_=h;fps_=n;nv12_=format==MFVideoFormat_NV12;
        LC_TRY(handler->SetCurrentMediaType(selected.Get()));
        try {fitted_.resize(size_t(w_)*h_);} catch (...) {return E_OUTOFMEMORY;}
        LC_TRY(allocator_->InitializeSampleAllocator(5,selected.Get()));
        initialized_=true;
        state_=MF_STREAM_STATE_RUNNING;
        try {worker_=std::thread([this]{run();});}
        catch (...) {state_=MF_STREAM_STATE_STOPPED; initialized_=false; allocator_->UninitializeSampleAllocator();return E_OUTOFMEMORY;}
        return events_->QueueEventParamVar(MEStreamStarted,GUID_NULL,S_OK,nullptr);
    }
    HRESULT stop() {
        std::lock_guard opLock(op_);
        bool wasRunning=false;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (shutdown_) return MF_E_SHUTDOWN;
            wasRunning = state_ != MF_STREAM_STATE_STOPPED;
            state_=MF_STREAM_STATE_STOPPED;
            for(auto& t : tokens_) t.Reset();
            pending_=read_=0; changed_.notify_all();
            lock.unlock();
            if(worker_.joinable()) worker_.join();
            if(initialized_) {
                initialized_=false;
                allocator_->UninitializeSampleAllocator();
                if (ownsAllocator_) { allocator_.Reset(); ownsAllocator_=false; }
            }
        }
        return wasRunning ? events_->QueueEventParamVar(MEStreamStopped,GUID_NULL,S_OK,nullptr) : S_OK;
    }
    void shutdown() {
        stop();
        std::lock_guard lock(mutex_);
        shutdown_=true; parent_=nullptr; allocator_.Reset(); manager_.Reset();
        channel_.close();
        if(events_) events_->Shutdown();
    }
    EVENT_METHODS
    KS_METHODS
    STDMETHODIMP GetMediaSource(IMFMediaSource** v) override {
        if(!v)return E_POINTER; *v=nullptr;
        std::lock_guard lock(mutex_);
        return (shutdown_||!parent_)?MF_E_SHUTDOWN:parent_->QueryInterface(IID_PPV_ARGS(v));
    }
    STDMETHODIMP GetStreamDescriptor(IMFStreamDescriptor** v) override {return descriptor_.CopyTo(v);}
    STDMETHODIMP RequestSample(IUnknown* token) override {
        std::lock_guard lock(mutex_);
        if(shutdown_) return MF_E_SHUTDOWN;
        if(state_!=MF_STREAM_STATE_RUNNING) return MF_E_INVALIDREQUEST;
        if(pending_==tokens_.size()) return MF_E_NOTACCEPTING;
        tokens_[(read_+pending_)%tokens_.size()]=token;
        ++pending_; changed_.notify_one();
        return S_OK;
    }
    STDMETHODIMP SetStreamState(MF_STREAM_STATE s) override {
        if(s==MF_STREAM_STATE_RUNNING) return start(nullptr);
        if(s==MF_STREAM_STATE_STOPPED) return stop();
        return MF_E_INVALID_STATE_TRANSITION;
    }
    STDMETHODIMP GetStreamState(MF_STREAM_STATE* s) override {
        if(!s)return E_POINTER; std::lock_guard lock(mutex_);*s=state_;return shutdown_?MF_E_SHUTDOWN:S_OK;
    }
};