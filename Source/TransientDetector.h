#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

// Onset timing is intentionally independent of spectral classification.
// A fast power envelope is compared to a delayed, decaying peak reference.
// A Schmitt-style latch disarms on a new attack and rearms only on a stable fall.
class TransientDetector
{
public:
    void prepare(double sr)
    {
        const auto lag=std::max(1,(int)std::lround(0.003*sr));
        historyFull.assign((std::size_t)lag,0.f);
        historyHigh.assign((std::size_t)lag,0.f);
        fastCoeff=(float)std::exp(-1.0/(0.0005*sr));
        peakCoeff=(float)std::exp(-2.0/(0.030*sr)); // power, not amplitude
        lowCoeff=(float)std::exp(-2.0*3.141592653589793*1200.0/sr);
        rearmSamples=std::max(1,(int)std::lround(0.0005*sr));
        reset();
    }

    void reset() noexcept
    {
        std::fill(historyFull.begin(),historyFull.end(),0.f);
        std::fill(historyHigh.begin(),historyHigh.end(),0.f);
        position=0;
        lowL=lowR=fastFull=fastHigh=peakFull=peakHigh=0.f;
        armed=true;
        quietSamples=0;
    }

    bool process(float left,float right,float thresholdPower) noexcept
    {
        if(historyFull.empty()) return false;
        lowL=lowCoeff*lowL+(1.f-lowCoeff)*left;
        lowR=lowCoeff*lowR+(1.f-lowCoeff)*right;
        const float hL=left-lowL, hR=right-lowR;
        const float inFull=0.5f*(left*left+right*right);
        const float inHigh=0.5f*(hL*hL+hR*hR);
        fastFull=fastCoeff*fastFull+(1.f-fastCoeff)*inFull;
        fastHigh=fastCoeff*fastHigh+(1.f-fastCoeff)*inHigh;
        constexpr float floor=0.0005f*0.0005f;
        const float refFull=std::max(floor,historyFull[position]);
        const float refHigh=std::max(floor,historyHigh[position]);
        peakFull=std::max(fastFull,peakFull*peakCoeff);
        peakHigh=std::max(fastHigh,peakHigh*peakCoeff);
        historyFull[position]=peakFull;
        historyHigh[position]=peakHigh;
        if(++position==historyFull.size()) position=0;

        const bool quiet=fastFull<1.5625f*refFull && fastHigh<1.5625f*refHigh;
        if(quiet) {
            quietSamples=std::min(rearmSamples,quietSamples+1);
            if(quietSamples>=rearmSamples) armed=true;
        } else {
            quietSamples=0;
        }
        const bool rising=fastFull>3.24f*refFull || fastHigh>3.24f*refHigh;
        if(armed && rising && fastFull>=thresholdPower) {
            armed=false;
            quietSamples=0;
            return true;
        }
        return false;
    }

private:
    std::vector<float> historyFull,historyHigh;
    std::size_t position=0;
    float fastCoeff=0.f,peakCoeff=0.f,lowCoeff=0.f;
    float lowL=0.f,lowR=0.f,fastFull=0.f,fastHigh=0.f,peakFull=0.f,peakHigh=0.f;
    int rearmSamples=1,quietSamples=0;
    bool armed=true;
};
