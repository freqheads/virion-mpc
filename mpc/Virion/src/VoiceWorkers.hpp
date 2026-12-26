#pragma once

#include "../../../include/virion/engine.hpp"
#include "mpc_plugin.h"
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

// Owned by the queued engine renderer. Only the engine worker can submit or
// wait for a job. The host callback keeps its existing nonblocking transport.
class VirionVoiceWorkers {
public:
    static constexpr size_t maxBanks=4;
    static constexpr size_t maxFrames=256;

    VirionVoiceWorkers(virion::Engine& primary,size_t count):count_(count) {
        banks_[0]=&primary;
        for(size_t i=1;i<count_;++i) {
            helpers_[i-1].engine=std::make_unique<virion::Engine>(primary);
            banks_[i]=helpers_[i-1].engine.get();
        }
    }
    void start() {
        for(size_t i=1;i<count_;++i)
            helpers_[i-1].thread=std::thread([this,i]{run(i);});
    }
    ~VirionVoiceWorkers() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_=true;
        }
        work_.notify_all();
        for(auto& helper:helpers_)if(helper.thread.joinable())helper.thread.join();
    }

    size_t count() const {return count_;}
    virion::Engine& bank(size_t i) {return *banks_[i];}
#ifdef VIRION_ADAPTER_TEST
    size_t inlineSpansForTest() const {return inlineSpans_;}
#endif

    void render(float* left,float* right,size_t frames) {
        for(size_t offset=0;offset<frames;) {
            const auto count=std::min(maxFrames,frames-offset);
            if(preferInline(count)) {
                for(size_t i=0;i<count_;++i)banks_[i]->renderVoiceBank(buffers_[i].data(),count);
#ifdef VIRION_ADAPTER_TEST
                ++inlineSpans_;
#endif
            } else {
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    frames_=count;
                    remaining_=count_-1;
                    ++generation_;
                }
                work_.notify_all();
                banks_[0]->renderVoiceBank(buffers_[0].data(),count);
                {
                    std::unique_lock<std::mutex> lock(mutex_);
                    done_.wait(lock,[this]{return remaining_==0;});
                }
            }
            for(size_t i=1;i<count_;++i)
                for(size_t frame=0;frame<count;++frame) {
                    buffers_[0][frame].left+=buffers_[i][frame].left;
                    buffers_[0][frame].right+=buffers_[i][frame].right;
                }
            banks_[0]->renderEffectsBus(buffers_[0].data(),left+offset,right+offset,count);
            offset+=count;
        }
    }

private:
    bool preferInline(size_t frames) const {
        // The four-bank 32-sample workload is small enough for the
        // coordinator to render without a helper wake-and-join cycle.
        constexpr size_t maxInlineFrames=32,maxInlineSynthesisVoices=64;
        if(count_!=maxBanks || frames>maxInlineFrames)return false;
        size_t capacity=0;
        for(const auto* bank:banks_)
            capacity+=bank->polyphonicNoteLimit()*bank->unisonVoicesPerNote();
        return capacity<=maxInlineSynthesisVoices;
    }

    void run(size_t bankIndex) {
        mpc::ScopedDenormalsOff denormalsOff;
        size_t seen=0;
        std::unique_lock<std::mutex> lock(mutex_);
        for(;;) {
            work_.wait(lock,[&]{return stop_ || generation_!=seen;});
            if(stop_)return;
            seen=generation_;
            const auto frames=frames_;
            lock.unlock();
            banks_[bankIndex]->renderVoiceBank(buffers_[bankIndex].data(),frames);
            lock.lock();
            if(--remaining_==0)done_.notify_one();
        }
    }

    struct Helper {
        std::unique_ptr<virion::Engine> engine;
        std::thread thread;
    };
    const size_t count_;
    std::array<Helper,maxBanks-1> helpers_;
    std::array<virion::Engine*,maxBanks> banks_{};
    std::array<std::array<virion::Stereo,maxFrames>,maxBanks> buffers_{};
    std::mutex mutex_;
    std::condition_variable work_,done_;
    size_t frames_=0,remaining_=0,generation_=0;
    bool stop_=false;
#ifdef VIRION_ADAPTER_TEST
    size_t inlineSpans_=0;
#endif
};
