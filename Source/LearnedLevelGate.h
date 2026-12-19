#pragma once
#include <algorithm>
#include <array>

namespace lm18 {
constexpr int minLevelExamples=3;
constexpr float noLevel=-160.f;
inline float medianLevel(std::array<float,8> values,int count) noexcept
{
    count=std::clamp(count,0,8);
    if(count==0) return noLevel;
    std::sort(values.begin(),values.begin()+count);
    const int mid=count/2;
    return count%2==1?values[(std::size_t)mid]:0.5f*(values[(std::size_t)(mid-1)]+values[(std::size_t)mid]);
}
inline bool passesLevel(float levelDb,float referenceDb,float toleranceDb,
                        bool enabled,int count,int minimumExamples=minLevelExamples) noexcept
{
    return !enabled || count<minimumExamples || levelDb>=referenceDb-toleranceDb;
}
}
