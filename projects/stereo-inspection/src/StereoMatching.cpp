#include "pch.h"
#include "StereoMatching.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <intrin.h>
#include <limits>
#include <opencv2/ximgproc/disparity_filter.hpp>
#include <vector>

using namespace cv;
using namespace std;

namespace
{
    
    constexpr float kInvalidDisparity = -1.0f;
    
    
    constexpr short kInvalidDisparity16 = numeric_limits<short>::min();

    
    
    
    const array<Point, 8> kSgmDirections =
    {
        Point(1, 0),
        Point(-1, 0),
        Point(0, 1),
        Point(0, -1),
        Point(1, 1),
        Point(-1, -1),
        Point(1, -1),
        Point(-1, 1)
    };

    template <typename T>
    T ClampValue(T value, T minValue, T maxValue)
    {
        return max(minValue, min(value, maxValue));
    }

    inline size_t PixelIndex(int x, int y, int width)
    {
        return static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x);
    }

    struct CrossArmLengths
    {
        vector<unsigned short> left;
        vector<unsigned short> right;
        vector<unsigned short> up;
        vector<unsigned short> down;
        vector<unsigned short> horizontalSupportSize;
        vector<unsigned int> crossSupportSize;
    };

    
    
    inline size_t VolumeIndex(int x, int y, int width, int disparityCount)
    {
        return (static_cast<size_t>(y) * width + static_cast<size_t>(x)) * static_cast<size_t>(disparityCount);
    }

    
    
    inline int HammingDistance(uint64_t lhs, uint64_t rhs)
    {
        return static_cast<int>(__popcnt64(lhs ^ rhs));
    }

    
    
    Mat ConvertToGray(const Mat& image)
    {
        if (image.empty())
        {
            return Mat();
        }

        if (image.channels() == 1)
        {
            return image.clone();
        }

        Mat gray;
        cvtColor(image, gray, COLOR_BGR2GRAY);
        return gray;
    }

    
    
    
    
    void ComputeCensusTransform(const Mat& grayImage, int radius, vector<uint64_t>& census)
    {
        const int width = grayImage.cols;
        const int height = grayImage.rows;

        census.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
        if (radius <= 0)
        {
            return;
        }

        for (int y = radius; y < height - radius; ++y)
        {
            for (int x = radius; x < width - radius; ++x)
            {
                uint64_t descriptor = 0;
                const unsigned char center = grayImage.at<unsigned char>(y, x);

                for (int dy = -radius; dy <= radius; ++dy)
                {
                    for (int dx = -radius; dx <= radius; ++dx)
                    {
                        if (dx == 0 && dy == 0)
                        {
                            continue;
                        }

                        descriptor <<= 1;
                        if (grayImage.at<unsigned char>(y + dy, x + dx) < center)
                        {
                            descriptor |= 1ULL;
                        }
                    }
                }

                census[static_cast<size_t>(y) * width + x] = descriptor;
            }
        }
    }

    
    
    
    
    
    
    
    
    
    
    
    void BuildAdCensusCostVolume(
        const Mat& referenceGray,
        const Mat& targetGray,
        const vector<uint64_t>& referenceCensus,
        const vector<uint64_t>& targetCensus,
        const StereoMatchingParams& params,
        int targetOffsetSign,
        vector<uint16_t>& costVolume)
    {
        const int width = referenceGray.cols;
        const int height = referenceGray.rows;
        const int disparityCount = params.numDisparities;

        costVolume.assign(static_cast<size_t>(width) * height * disparityCount, 0);

        for (int y = 0; y < height; ++y)
        {
            const unsigned char* referenceRow = referenceGray.ptr<unsigned char>(y);
            const unsigned char* targetRow = targetGray.ptr<unsigned char>(y);

            for (int x = 0; x < width; ++x)
            {
                const size_t pixelIndex = VolumeIndex(x, y, width, disparityCount);
                const uint64_t referenceDescriptor = referenceCensus[static_cast<size_t>(y) * width + x];

                for (int d = 0; d < disparityCount; ++d)
                {
                    const int disparity = params.minDisparity + d;
                    const int matchX = x + targetOffsetSign * disparity;

                    
                    
                    if (matchX < 0 || matchX >= width)
                    {
                        costVolume[pixelIndex + d] = static_cast<uint16_t>(params.invalidCost);
                        continue;
                    }

                    const int ad = min(
                        abs(static_cast<int>(referenceRow[x]) - static_cast<int>(targetRow[matchX])),
                        params.adTruncation);
                    const uint64_t targetDescriptor = targetCensus[static_cast<size_t>(y) * width + matchX];
                    const int censusCost = HammingDistance(referenceDescriptor, targetDescriptor);

                    const int totalCost =
                        params.costAdWeight * ad +
                        params.costCensusWeight * censusCost;

                    costVolume[pixelIndex + d] = static_cast<uint16_t>(totalCost);
                }
            }
        }
    }

    
    
    
    
    unsigned short MeasureCrossArmLength(
        const Mat& grayImage,
        int x,
        int y,
        int stepX,
        int stepY,
        int maxArmLength,
        int intensityThreshold)
    {
        const int width = grayImage.cols;
        const int height = grayImage.rows;
        const int centerValue = static_cast<int>(grayImage.at<unsigned char>(y, x));
        int previousValue = centerValue;
        unsigned short length = 0;
        
        for (int step = 1; step <= maxArmLength; ++step)
        {
            const int nx = x + stepX * step;
            const int ny = y + stepY * step;
            if (nx < 0 || nx >= width || ny < 0 || ny >= height)
            {
                break;
            }

            const int currentValue = static_cast<int>(grayImage.at<unsigned char>(ny, nx));
            if (abs(centerValue - currentValue) > intensityThreshold ||
                abs(previousValue - currentValue) > intensityThreshold)
            {
                break;
            }

            ++length;
            previousValue = currentValue;
        }

        return length;
    }

    
    
    
    bool ComputeCrossArmLengths(
        const Mat& referenceGray,
        int maxArmLength,
        int intensityThreshold,
        CrossArmLengths& arms)
    {
        if (referenceGray.empty() || maxArmLength <= 0)
        {
            return false;
        }

        const int width = referenceGray.cols;
        const int height = referenceGray.rows;
        const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);

        arms.left.assign(pixelCount, 0);
        arms.right.assign(pixelCount, 0);
        arms.up.assign(pixelCount, 0);
        arms.down.assign(pixelCount, 0);
        arms.horizontalSupportSize.assign(pixelCount, 1);
        arms.crossSupportSize.assign(pixelCount, 1);

        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                const size_t index = PixelIndex(x, y, width);
                
                arms.left[index] = MeasureCrossArmLength(referenceGray, x, y, -1, 0, maxArmLength, intensityThreshold);
                arms.right[index] = MeasureCrossArmLength(referenceGray, x, y, 1, 0, maxArmLength, intensityThreshold);
                arms.up[index] = MeasureCrossArmLength(referenceGray, x, y, 0, -1, maxArmLength, intensityThreshold);
                arms.down[index] = MeasureCrossArmLength(referenceGray, x, y, 0, 1, maxArmLength, intensityThreshold);

                arms.horizontalSupportSize[index] = static_cast<unsigned short>(
                    1 + static_cast<int>(arms.left[index]) + static_cast<int>(arms.right[index]));
            }
        }

        vector<unsigned int> countPrefix(static_cast<size_t>(height) + 1, 0);
        for (int x = 0; x < width; ++x)
        {
            countPrefix[0] = 0;
            for (int y = 0; y < height; ++y)
            {
                const size_t index = PixelIndex(x, y, width);
                countPrefix[static_cast<size_t>(y) + 1] =
                    countPrefix[static_cast<size_t>(y)] + static_cast<unsigned int>(arms.horizontalSupportSize[index]);
            }

            for (int y = 0; y < height; ++y)
            {
                const size_t index = PixelIndex(x, y, width);
                const int top = y - static_cast<int>(arms.up[index]);
                const int bottom = y + static_cast<int>(arms.down[index]);
                arms.crossSupportSize[index] =
                    countPrefix[static_cast<size_t>(bottom) + 1] - countPrefix[static_cast<size_t>(top)];
            }
        }

        return true;
    }

    
    
    
    
    
    
    void ApplyCrossBasedCostAggregationIteration(
        const CrossArmLengths& arms,
        int width,
        int height,
        int disparityCount,
        const vector<uint16_t>& inputCostVolume,
        vector<uint16_t>& outputCostVolume)
    {
        vector<unsigned int> horizontalSums(inputCostVolume.size(), 0);
        vector<unsigned int> prefix(static_cast<size_t>(max(width, height)) + 1, 0);

        for (int y = 0; y < height; ++y)
        {
            for (int d = 0; d < disparityCount; ++d)
            {
                prefix[0] = 0;
                for (int x = 0; x < width; ++x)
                {
                    prefix[static_cast<size_t>(x) + 1] =
                        prefix[static_cast<size_t>(x)] + inputCostVolume[VolumeIndex(x, y, width, disparityCount) + d];
                }

                for (int x = 0; x < width; ++x)
                {
                    const size_t pixelIndex = PixelIndex(x, y, width);
                    
                    const int left = x - static_cast<int>(arms.left[pixelIndex]);
                    const int right = x + static_cast<int>(arms.right[pixelIndex]);
                    const unsigned int sum =
                        prefix[static_cast<size_t>(right) + 1] - prefix[static_cast<size_t>(left)];
                    horizontalSums[VolumeIndex(x, y, width, disparityCount) + d] = sum;
                }
            }
        }

        outputCostVolume.assign(inputCostVolume.size(), 0);
        for (int x = 0; x < width; ++x)
        {
            for (int d = 0; d < disparityCount; ++d)
            {
                prefix[0] = 0;
                for (int y = 0; y < height; ++y)
                {
                    prefix[static_cast<size_t>(y) + 1] =
                        prefix[static_cast<size_t>(y)] + horizontalSums[VolumeIndex(x, y, width, disparityCount) + d];
                }

                for (int y = 0; y < height; ++y)
                {
                    const size_t pixelIndex = PixelIndex(x, y, width);
                    const int top = y - static_cast<int>(arms.up[pixelIndex]);
                    const int bottom = y + static_cast<int>(arms.down[pixelIndex]);
                    const unsigned int sum =
                        prefix[static_cast<size_t>(bottom) + 1] - prefix[static_cast<size_t>(top)];
                    const unsigned int supportSize = max(1u, arms.crossSupportSize[pixelIndex]);
                    outputCostVolume[VolumeIndex(x, y, width, disparityCount) + d] =
                        static_cast<uint16_t>((sum + supportSize / 2u) / supportSize);
                }
            }
        }
    }

    
    
    
    void ApplyCrossBasedCostAggregation(
        const Mat& referenceGray,
        const StereoMatchingParams& params,
        vector<uint16_t>& costVolume)
    {
        if (costVolume.empty() || params.cbcaIterations <= 0 || params.cbcaMaxArmLength <= 0)
        {
            return;
        }

        CrossArmLengths arms;
        if (!ComputeCrossArmLengths(
            referenceGray,
            params.cbcaMaxArmLength,
            max(0, params.cbcaIntensityThreshold),
            arms))
        {
            return;
        }

        vector<uint16_t> aggregated;
        for (int iteration = 0; iteration < params.cbcaIterations; ++iteration)
        {
            ApplyCrossBasedCostAggregationIteration(
                arms,
                referenceGray.cols,
                referenceGray.rows,
                params.numDisparities,
                costVolume,
                aggregated);
            costVolume.swap(aggregated);
        }
    }

    
    
    
    
    
    
    
    
    
    
    
    
    
    
    
    
    
    void AggregateDirection(
        const vector<uint16_t>& costVolume,
        int width,
        int height,
        int disparityCount,
        int p1,
        int p2,
        const Point& direction,
        vector<int>& aggregatedCosts)
    {
        vector<int> pathCosts(costVolume.size(), 0);
        const int infinity = numeric_limits<int>::max() / 4;

        const int yStart = (direction.y >= 0) ? 0 : (height - 1);
        const int yEnd = (direction.y >= 0) ? height : -1;
        const int yStep = (direction.y >= 0) ? 1 : -1;
        const int xStart = (direction.x >= 0) ? 0 : (width - 1);
        const int xEnd = (direction.x >= 0) ? width : -1;
        const int xStep = (direction.x >= 0) ? 1 : -1;

        for (int y = yStart; y != yEnd; y += yStep)
        {
            for (int x = xStart; x != xEnd; x += xStep)
            {
                const size_t currentIndex = VolumeIndex(x, y, width, disparityCount);
                        
                const int prevX = x - direction.x;
                const int prevY = y - direction.y;

                if (prevX < 0 || prevX >= width || prevY < 0 || prevY >= height)
                {
                    for (int d = 0; d < disparityCount; ++d)
                    {
                        const int cost = static_cast<int>(costVolume[currentIndex + d]);
                        
                        pathCosts[currentIndex + d] = cost;
                        aggregatedCosts[currentIndex + d] += cost;
                    }
                    continue;
                }

                const size_t prevIndex = VolumeIndex(prevX, prevY, width, disparityCount);
                int prevMin = pathCosts[prevIndex];
                for (int d = 1; d < disparityCount; ++d)
                {
                    prevMin = min(prevMin, pathCosts[prevIndex + d]);
                }

                for (int d = 0; d < disparityCount; ++d)
                {
                    
                    const int same = pathCosts[prevIndex + d];
                    const int minus = (d > 0) ? pathCosts[prevIndex + d - 1] + p1 : infinity;
                    const int plus = (d + 1 < disparityCount) ? pathCosts[prevIndex + d + 1] + p1 : infinity;
                    const int jump = prevMin + p2;

                    
                    
                    
                    
                    const int smoothCost = min(min(same, minus), min(plus, jump));
                    const int currentCost = static_cast<int>(costVolume[currentIndex + d]) + smoothCost - prevMin;

                    pathCosts[currentIndex + d] = currentCost;
                    aggregatedCosts[currentIndex + d] += currentCost;
                }
            }
        }
    }

    bool ComputeAggregatedCosts(
        const Mat& referenceGray,
        const Mat& targetGray,
        const vector<uint64_t>& referenceCensus,
        const vector<uint64_t>& targetCensus,
        const StereoMatchingParams& params,
        int targetOffsetSign,
        vector<int>& aggregatedCosts)
    {
        if (referenceGray.empty() || targetGray.empty() || referenceGray.size() != targetGray.size())
        {
            return false;
        }

        vector<uint16_t> costVolume;
        BuildAdCensusCostVolume(
            referenceGray,
            targetGray,
            referenceCensus,
            targetCensus,
            params,
            targetOffsetSign,
            costVolume);

        
        
        
        
        ApplyCrossBasedCostAggregation(referenceGray, params, costVolume);

        aggregatedCosts.assign(costVolume.size(), 0);
        const int directionCount = ClampValue(
            params.sgmDirectionCount,
            1,
            static_cast<int>(kSgmDirections.size()));
        for (int directionIndex = 0; directionIndex < directionCount; ++directionIndex)
        {
            AggregateDirection(
                costVolume,
                referenceGray.cols,
                referenceGray.rows,
                params.numDisparities,
                params.p1,
                params.p2,
                kSgmDirections[directionIndex],
                aggregatedCosts);
        }

        return true;
    }

    
    
    
    
    
    
    
    
    
    void SelectDisparityWithWta(
        const vector<int>& aggregatedCosts,
        int width,
        int height,
        int disparityCount,
        int minDisparity,
        int uniquenessMargin,
        Mat& disparity32f)
    {
        disparity32f = Mat(height, width, CV_32FC1, Scalar(kInvalidDisparity));

        for (int y = 0; y < height; ++y)
        {
            float* disparityRow = disparity32f.ptr<float>(y);
            for (int x = 0; x < width; ++x)
            {
                const size_t baseIndex = VolumeIndex(x, y, width, disparityCount);
                int bestIndex = 0;
                int bestCost = aggregatedCosts[baseIndex];
                int secondBestCost = numeric_limits<int>::max();

                for (int d = 1; d < disparityCount; ++d)
                {
                    const int cost = aggregatedCosts[baseIndex + d];
                    if (cost < bestCost)
                    {
                        secondBestCost = bestCost;
                        bestCost = cost;
                        bestIndex = d;
                    }
                    else if (cost < secondBestCost)
                    {
                        secondBestCost = cost;
                    }
                }

                if (secondBestCost - bestCost <= uniquenessMargin)
                {
                    disparityRow[x] = kInvalidDisparity;
                    continue;
                }

                float refinedDisparity = static_cast<float>(minDisparity + bestIndex);
                if (bestIndex > 0 && bestIndex + 1 < disparityCount)
                {
                    const float prevCost = static_cast<float>(aggregatedCosts[baseIndex + bestIndex - 1]);
                    const float currentCost = static_cast<float>(aggregatedCosts[baseIndex + bestIndex]);
                    const float nextCost = static_cast<float>(aggregatedCosts[baseIndex + bestIndex + 1]);
                    const float denominator = prevCost + nextCost - 2.0f * currentCost;

                    if (fabs(denominator) > 1e-5f)
                    {
                        
                        
                        
                        const float offset = 0.5f * (prevCost - nextCost) / denominator;
                        refinedDisparity += ClampValue(offset, -1.0f, 1.0f);
                    }
                }

                disparityRow[x] = refinedDisparity;
            }
        }
    }

    bool ComputeCustomDisparity(
        const Mat& referenceGray,
        const Mat& targetGray,
        const vector<uint64_t>& referenceCensus,
        const vector<uint64_t>& targetCensus,
        const StereoMatchingParams& params,
        int targetOffsetSign,
        Mat& disparity32f)
    {
        vector<int> aggregatedCosts;
        if (!ComputeAggregatedCosts(
            referenceGray,
            targetGray,
            referenceCensus,
            targetCensus,
            params,
            targetOffsetSign,
            aggregatedCosts))
        {
            return false;
        }

        SelectDisparityWithWta(
            aggregatedCosts,
            referenceGray.cols,
            referenceGray.rows,
            params.numDisparities,
            params.minDisparity,
            params.uniquenessMargin,
            disparity32f);
        return !disparity32f.empty();
    }

    int CountValidDisparities(const Mat& disparity32f)
    {
        int validCount = 0;
        for (int y = 0; y < disparity32f.rows; ++y)
        {
            const float* row = disparity32f.ptr<float>(y);
            for (int x = 0; x < disparity32f.cols; ++x)
            {
                if (row[x] >= 0.0f)
                {
                    ++validCount;
                }
            }
        }
        return validCount;
    }

    
    
    
    
    
    
    
    
    int CrossCheckDisparities(Mat& leftDisparity, const Mat& rightDisparity, float maxDifference)
    {
        int failCount = 0;
        for (int y = 0; y < leftDisparity.rows; ++y)
        {
            float* leftRow = leftDisparity.ptr<float>(y);
            const float* rightRow = rightDisparity.ptr<float>(y);

            for (int x = 0; x < leftDisparity.cols; ++x)
            {
                const float disparity = leftRow[x];
                if (disparity < 0.0f)
                {
                    continue;
                }

                const int matchX = x - cvRound(disparity);
                if (matchX < 0 || matchX >= rightDisparity.cols)
                {
                    leftRow[x] = kInvalidDisparity;
                    ++failCount;
                    continue;
                }

                const float reverseDisparity = rightRow[matchX];
                if (reverseDisparity < 0.0f || fabs(disparity - reverseDisparity) > maxDifference)
                {
                    leftRow[x] = kInvalidDisparity;
                    ++failCount;
                }
            }
        }
        return failCount;
    }

    
    
    void FilterSpecklesInDisparity(Mat& disparity32f, int speckleWindowSize, int speckleRange)
    {
        if (disparity32f.empty() || speckleWindowSize <= 0)
        {
            return;
        }

        Mat disparity16s(disparity32f.size(), CV_16S, Scalar(kInvalidDisparity16));
        for (int y = 0; y < disparity32f.rows; ++y)
        {
            const float* srcRow = disparity32f.ptr<float>(y);
            short* dstRow = disparity16s.ptr<short>(y);

            for (int x = 0; x < disparity32f.cols; ++x)
            {
                if (srcRow[x] >= 0.0f)
                {
                    dstRow[x] = static_cast<short>(lround(srcRow[x] * 16.0f));
                }
            }
        }

        filterSpeckles(disparity16s, kInvalidDisparity16, speckleWindowSize, speckleRange * 16);

        for (int y = 0; y < disparity32f.rows; ++y)
        {
            float* dstRow = disparity32f.ptr<float>(y);
            const short* srcRow = disparity16s.ptr<short>(y);

            for (int x = 0; x < disparity32f.cols; ++x)
            {
                dstRow[x] = (srcRow[x] == kInvalidDisparity16)
                    ? kInvalidDisparity
                    : static_cast<float>(srcRow[x]) / 16.0f;
            }
        }
    }

    
    
    
    void FillSmallInvalidGaps(Mat& disparity32f, int maxGapWidth, float maxNeighborDifference)
    {
        if (disparity32f.empty() || maxGapWidth <= 0)
        {
            return;
        }

        for (int y = 0; y < disparity32f.rows; ++y)
        {
            float* row = disparity32f.ptr<float>(y);
            int x = 0;
            while (x < disparity32f.cols)
            {
                if (row[x] >= 0.0f)
                {
                    ++x;
                    continue;
                }

                const int gapStart = x;
                while (x < disparity32f.cols && row[x] < 0.0f)
                {
                    ++x;
                }

                const int gapEnd = x - 1;
                const int gapWidth = gapEnd - gapStart + 1;
                const int leftIndex = gapStart - 1;
                const int rightIndex = x;

                if (gapWidth > maxGapWidth || leftIndex < 0 || rightIndex >= disparity32f.cols)
                {
                    continue;
                }

                const float leftValue = row[leftIndex];
                const float rightValue = row[rightIndex];
                if (leftValue < 0.0f || rightValue < 0.0f || fabs(leftValue - rightValue) > maxNeighborDifference)
                {
                    continue;
                }

                for (int offset = 0; offset < gapWidth; ++offset)
                {
                    const float alpha = static_cast<float>(offset + 1) / static_cast<float>(gapWidth + 1);
                    row[gapStart + offset] = leftValue + (rightValue - leftValue) * alpha;
                }
            }
        }
    }

    
    
    
    void FillSmallInvalidGapsVertical(Mat& disparity32f, int maxGapHeight, float maxNeighborDifference)
    {
        if (disparity32f.empty() || maxGapHeight <= 0)
        {
            return;
        }

        for (int x = 0; x < disparity32f.cols; ++x)
        {
            int y = 0;
            while (y < disparity32f.rows)
            {
                const float currentValue = disparity32f.at<float>(y, x);
                if (currentValue >= 0.0f)
                {
                    ++y;
                    continue;
                }

                const int gapStart = y;
                while (y < disparity32f.rows && disparity32f.at<float>(y, x) < 0.0f)
                {
                    ++y;
                }

                const int gapEnd = y - 1;
                const int gapHeight = gapEnd - gapStart + 1;
                const int topIndex = gapStart - 1;
                const int bottomIndex = y;

                if (gapHeight > maxGapHeight || topIndex < 0 || bottomIndex >= disparity32f.rows)
                {
                    continue;
                }

                const float topValue = disparity32f.at<float>(topIndex, x);
                const float bottomValue = disparity32f.at<float>(bottomIndex, x);
                if (topValue < 0.0f || bottomValue < 0.0f || fabs(topValue - bottomValue) > maxNeighborDifference)
                {
                    continue;
                }

                for (int offset = 0; offset < gapHeight; ++offset)
                {
                    const float alpha = static_cast<float>(offset + 1) / static_cast<float>(gapHeight + 1);
                    disparity32f.at<float>(gapStart + offset, x) = topValue + (bottomValue - topValue) * alpha;
                }
            }
        }
    }

    
    
    
    
    void PropagateDisparityHorizontally(Mat& disparity32f, int maxDistance)
    {
        if (disparity32f.empty() || maxDistance <= 0)
        {
            return;
        }

        for (int y = 0; y < disparity32f.rows; ++y)
        {
            float* row = disparity32f.ptr<float>(y);
            vector<int> leftIndex(disparity32f.cols, -1);
            vector<int> rightIndex(disparity32f.cols, -1);

            int lastValid = -1;
            for (int x = 0; x < disparity32f.cols; ++x)
            {
                if (row[x] >= 0.0f)
                {
                    lastValid = x;
                }
                leftIndex[x] = lastValid;
            }

            lastValid = -1;
            for (int x = disparity32f.cols - 1; x >= 0; --x)
            {
                if (row[x] >= 0.0f)
                {
                    lastValid = x;
                }
                rightIndex[x] = lastValid;
            }

            for (int x = 0; x < disparity32f.cols; ++x)
            {
                if (row[x] >= 0.0f)
                {
                    continue;
                }

                const int li = leftIndex[x];
                const int ri = rightIndex[x];
                const bool hasLeft = li >= 0 && (x - li) <= maxDistance;
                const bool hasRight = ri >= 0 && (ri - x) <= maxDistance;

                if (!hasLeft && !hasRight)
                {
                    continue;
                }

                if (hasLeft && hasRight)
                {
                    const float leftValue = row[li];
                    const float rightValue = row[ri];
                    const int leftDistance = x - li;
                    const int rightDistance = ri - x;

                    if (fabs(leftValue - rightValue) <= 8.0f)
                    {
                        const float alpha = static_cast<float>(leftDistance) / static_cast<float>(leftDistance + rightDistance);
                        row[x] = leftValue + (rightValue - leftValue) * alpha;
                    }
                    else
                    {
                        row[x] = (leftDistance <= rightDistance) ? leftValue : rightValue;
                    }
                }
                else
                {
                    row[x] = hasLeft ? row[li] : row[ri];
                }
            }
        }
    }

    
    
    
    void PropagateDisparityVertically(Mat& disparity32f, int maxDistance)
    {
        if (disparity32f.empty() || maxDistance <= 0)
        {
            return;
        }

        for (int x = 0; x < disparity32f.cols; ++x)
        {
            vector<int> topIndex(disparity32f.rows, -1);
            vector<int> bottomIndex(disparity32f.rows, -1);

            int lastValid = -1;
            for (int y = 0; y < disparity32f.rows; ++y)
            {
                if (disparity32f.at<float>(y, x) >= 0.0f)
                {
                    lastValid = y;
                }
                topIndex[y] = lastValid;
            }

            lastValid = -1;
            for (int y = disparity32f.rows - 1; y >= 0; --y)
            {
                if (disparity32f.at<float>(y, x) >= 0.0f)
                {
                    lastValid = y;
                }
                bottomIndex[y] = lastValid;
            }

            for (int y = 0; y < disparity32f.rows; ++y)
            {
                float& value = disparity32f.at<float>(y, x);
                if (value >= 0.0f)
                {
                    continue;
                }

                const int ti = topIndex[y];
                const int bi = bottomIndex[y];
                const bool hasTop = ti >= 0 && (y - ti) <= maxDistance;
                const bool hasBottom = bi >= 0 && (bi - y) <= maxDistance;

                if (!hasTop && !hasBottom)
                {
                    continue;
                }

                if (hasTop && hasBottom)
                {
                    const float topValue = disparity32f.at<float>(ti, x);
                    const float bottomValue = disparity32f.at<float>(bi, x);
                    const int topDistance = y - ti;
                    const int bottomDistance = bi - y;

                    if (fabs(topValue - bottomValue) <= 8.0f)
                    {
                        const float alpha = static_cast<float>(topDistance) / static_cast<float>(topDistance + bottomDistance);
                        value = topValue + (bottomValue - topValue) * alpha;
                    }
                    else
                    {
                        value = (topDistance <= bottomDistance) ? topValue : bottomValue;
                    }
                }
                else
                {
                    value = hasTop ? disparity32f.at<float>(ti, x) : disparity32f.at<float>(bi, x);
                }
            }
        }
    }

    
    
    
    void FillRemainingInvalidFromNeighbors(Mat& disparity32f, int passCount)
    {
        if (disparity32f.empty() || passCount <= 0)
        {
            return;
        }

        for (int pass = 0; pass < passCount; ++pass)
        {
            Mat next = disparity32f.clone();
            bool filledAny = false;

            for (int y = 0; y < disparity32f.rows; ++y)
            {
                for (int x = 0; x < disparity32f.cols; ++x)
                {
                    if (disparity32f.at<float>(y, x) >= 0.0f)
                    {
                        continue;
                    }

                    float sum = 0.0f;
                    float weightSum = 0.0f;
                    for (int dy = -1; dy <= 1; ++dy)
                    {
                        for (int dx = -1; dx <= 1; ++dx)
                        {
                            if (dx == 0 && dy == 0)
                            {
                                continue;
                            }

                            const int nx = x + dx;
                            const int ny = y + dy;
                            if (nx < 0 || nx >= disparity32f.cols || ny < 0 || ny >= disparity32f.rows)
                            {
                                continue;
                            }

                            const float neighbor = disparity32f.at<float>(ny, nx);
                            if (neighbor < 0.0f)
                            {
                                continue;
                            }

                            const float weight = (dx == 0 || dy == 0) ? 1.0f : 0.707f;
                            sum += neighbor * weight;
                            weightSum += weight;
                        }
                    }

                    if (weightSum > 0.0f)
                    {
                        next.at<float>(y, x) = sum / weightSum;
                        filledAny = true;
                    }
                }
            }

            disparity32f = next;
            if (!filledAny)
            {
                break;
            }
        }
    }

    
    
    void MedianSmoothDisparity(Mat& disparity32f)
    {
        if (disparity32f.empty())
        {
            return;
        }

        Mat validMask = disparity32f >= 0.0f;
        Mat working = disparity32f.clone();
        working.setTo(0.0f, ~validMask);

        Mat smoothed;
        medianBlur(working, smoothed, 3);
        smoothed.copyTo(disparity32f, validMask);
    }

    
    
    
    void BilateralSmoothDisparity(Mat& disparity32f, int diameter, double sigmaColor, double sigmaSpace)
    {
        if (disparity32f.empty() || diameter <= 0)
        {
            return;
        }

        Mat smoothed;
        bilateralFilter(disparity32f, smoothed, diameter, sigmaColor, sigmaSpace);
        disparity32f = smoothed;
    }

    
    
    
    
    
    
    void DensifyDisparityMap(
        Mat& disparity32f,
        int maxHoleFillWidth,
        int maxPropagationDistance,
        int fillPassCount,
        int smoothingDiameter,
        double smoothingSigmaColor,
        double smoothingSigmaSpace)
    {
        if (disparity32f.empty())
        {
            return;
        }

        FillSmallInvalidGaps(disparity32f, maxHoleFillWidth, 8.0f);
        FillSmallInvalidGapsVertical(disparity32f, maxHoleFillWidth, 8.0f);
        PropagateDisparityHorizontally(disparity32f, maxPropagationDistance);
        PropagateDisparityVertically(disparity32f, maxPropagationDistance);
        FillRemainingInvalidFromNeighbors(disparity32f, fillPassCount);
        if (smoothingDiameter > 0)
        {
            
            MedianSmoothDisparity(disparity32f);
            BilateralSmoothDisparity(disparity32f, smoothingDiameter, smoothingSigmaColor, smoothingSigmaSpace);
        }
    }

    bool CollectPercentileRange(
        const Mat& values32f,
        const Mat& validMask,
        float lowPercent,
        float highPercent,
        double& lowValue,
        double& highValue)
    {
        vector<float> samples;
        samples.reserve(static_cast<size_t>(values32f.rows) * values32f.cols / 2);

        for (int y = 0; y < values32f.rows; ++y)
        {
            const float* valueRow = values32f.ptr<float>(y);
            const unsigned char* maskRow = validMask.ptr<unsigned char>(y);

            for (int x = 0; x < values32f.cols; ++x)
            {
                if (maskRow[x] != 0)
                {
                    samples.push_back(valueRow[x]);
                }
            }
        }

        if (samples.empty())
        {
            return false;
        }

        sort(samples.begin(), samples.end());
        const size_t lowIndex = static_cast<size_t>(ClampValue(lowPercent, 0.0f, 100.0f) * 0.01f * static_cast<float>(samples.size() - 1));
        const size_t highIndex = static_cast<size_t>(ClampValue(highPercent, 0.0f, 100.0f) * 0.01f * static_cast<float>(samples.size() - 1));

        lowValue = samples[lowIndex];
        highValue = samples[highIndex];
        return highValue > lowValue;
    }

    
    
    
    
    Mat CreateDisparityVisualization(const Mat& disparity32f)
    {
        Mat validMask = disparity32f >= 0.0f;
        if (countNonZero(validMask) == 0)
        {
            return Mat(disparity32f.size(), CV_8UC1, Scalar(0));
        }

        double lowValue = 0.0;
        double highValue = 0.0;
        if (!CollectPercentileRange(disparity32f, validMask, 2.0f, 98.0f, lowValue, highValue))
        {
            highValue = lowValue + 1.0;
        }

        Mat normalized(disparity32f.size(), CV_8UC1, Scalar(0));
        const double scale = 255.0 / (highValue - lowValue);

        for (int y = 0; y < disparity32f.rows; ++y)
        {
            const float* disparityRow = disparity32f.ptr<float>(y);
            const unsigned char* maskRow = validMask.ptr<unsigned char>(y);
            unsigned char* normalizedRow = normalized.ptr<unsigned char>(y);

            for (int x = 0; x < disparity32f.cols; ++x)
            {
                if (maskRow[x] == 0)
                {
                    normalizedRow[x] = 0;
                    continue;
                }

                const double scaled = (disparityRow[x] - lowValue) * scale;
                normalizedRow[x] = static_cast<unsigned char>(ClampValue(scaled, 0.0, 255.0));
            }
        }

        normalized.setTo(0, ~validMask);
        return normalized;
    }

    
    
    
    
    
    
    
    
    
    
    
    void ComputeDepthMap(const Mat& disparity32f, double focalLengthPixels, double baselineMillimeters, Mat& depth32f)
    {
        depth32f = Mat(disparity32f.size(), CV_32FC1, Scalar(0));
        if (focalLengthPixels <= 0.0 || baselineMillimeters <= 0.0)
        {
            return;
        }

        const double numerator = focalLengthPixels * baselineMillimeters;
        for (int y = 0; y < disparity32f.rows; ++y)
        {
            const float* disparityRow = disparity32f.ptr<float>(y);
            float* depthRow = depth32f.ptr<float>(y);

            for (int x = 0; x < disparity32f.cols; ++x)
            {
                if (disparityRow[x] > 0.0f)
                {
                    depthRow[x] = static_cast<float>(numerator / disparityRow[x]);
                }
            }
        }
    }

    
    
    
    
    Mat CreateDepthVisualization(const Mat& depth32f)
    {
        Mat validMask = depth32f > 0.0f;
        if (countNonZero(validMask) == 0)
        {
            return Mat(depth32f.size(), CV_8UC3, Scalar(0, 0, 0));
        }

        double lowValue = 0.0;
        double highValue = 0.0;
        if (!CollectPercentileRange(depth32f, validMask, 5.0f, 95.0f, lowValue, highValue))
        {
            highValue = lowValue + 1.0;
        }

        Mat normalized(depth32f.size(), CV_8UC1, Scalar(0));
        const double scale = 255.0 / (highValue - lowValue);

        for (int y = 0; y < depth32f.rows; ++y)
        {
            const float* depthRow = depth32f.ptr<float>(y);
            const unsigned char* maskRow = validMask.ptr<unsigned char>(y);
            unsigned char* normalizedRow = normalized.ptr<unsigned char>(y);

            for (int x = 0; x < depth32f.cols; ++x)
            {
                if (maskRow[x] == 0)
                {
                    normalizedRow[x] = 0;
                    continue;
                }

                const double inverted = (highValue - depthRow[x]) * scale;
                normalizedRow[x] = static_cast<unsigned char>(ClampValue(inverted, 0.0, 255.0));
            }
        }

        Mat colorized;
        applyColorMap(normalized, colorized, COLORMAP_JET);
        colorized.setTo(Scalar(0, 0, 0), ~validMask);
        return colorized;
    }

    StereoMatchingMetrics ComputeMetrics(const Mat& disparity32f, int lrFailCount)
    {
        StereoMatchingMetrics metrics;
        const int totalPixels = disparity32f.rows * disparity32f.cols;
        if (totalPixels <= 0)
        {
            return metrics;
        }

        const int validCount = CountValidDisparities(disparity32f);
        const int holeCount = totalPixels - validCount;

        metrics.validPercent = (static_cast<double>(validCount) * 100.0) / static_cast<double>(totalPixels);
        metrics.holePercent = (static_cast<double>(holeCount) * 100.0) / static_cast<double>(totalPixels);
        metrics.lrFailPercent = (static_cast<double>(lrFailCount) * 100.0) / static_cast<double>(totalPixels);
        return metrics;
    }

    
    
    void FinalizeResult(
        const Mat& disparity32f,
        double focalLengthPixels,
        double baselineMillimeters,
        int lrFailCount,
        StereoMatchingResult& result)
    {
        result.disparity32f = disparity32f.clone();
        result.disparityVis = CreateDisparityVisualization(result.disparity32f);
        ComputeDepthMap(result.disparity32f, focalLengthPixels, baselineMillimeters, result.depth32f);
        result.depthVis = CreateDepthVisualization(result.depth32f);
        result.metrics = ComputeMetrics(result.disparity32f, lrFailCount);
    }

    
    
    int AlignNumDisparities(int requested, int width)
    {
        const int clamped = max(16, min(requested, width - 1));
        const int aligned = ((clamped + 15) / 16) * 16;
        return min(aligned, ((width - 1) / 16) * 16);
    }

    Ptr<StereoSGBM> CreateStereoSgbmMatcher(const StereoSgbmParams& params, bool rightReference)
    {
        int blockSize = max(3, params.blockSize);
        if ((blockSize % 2) == 0)
        {
            ++blockSize;
        }

        const int minDisparity = rightReference
            ? -(params.minDisparity + params.numDisparities - 1)
            : params.minDisparity;

        Ptr<StereoSGBM> matcher = StereoSGBM::create(
            minDisparity,
            params.numDisparities,
            blockSize);

        matcher->setP1(8 * blockSize * blockSize);
        matcher->setP2(32 * blockSize * blockSize);
        matcher->setPreFilterCap(params.preFilterCap);
        matcher->setUniquenessRatio(params.uniquenessRatio);
        matcher->setSpeckleWindowSize(params.speckleWindowSize);
        matcher->setSpeckleRange(params.speckleRange);
        matcher->setDisp12MaxDiff(params.disp12MaxDiff);
        matcher->setMode(StereoSGBM::MODE_SGBM_3WAY);
        return matcher;
    }

    void ConvertSgbmDisparity16sTo32f(
        const Mat& disparity16s,
        const StereoSgbmParams& params,
        bool rightReference,
        Mat& disparity32f)
    {
        disparity32f = Mat(disparity16s.size(), CV_32FC1, Scalar(kInvalidDisparity));
        for (int y = 0; y < disparity16s.rows; ++y)
        {
            const short* srcRow = disparity16s.ptr<short>(y);
            float* dstRow = disparity32f.ptr<float>(y);

            for (int x = 0; x < disparity16s.cols; ++x)
            {
                const float disparity = static_cast<float>(srcRow[x]) / 16.0f;
                if (rightReference)
                {
                    if (disparity < 0.0f)
                    {
                        dstRow[x] = -disparity;
                    }
                }
                else
                {
                    if (disparity >= static_cast<float>(params.minDisparity))
                    {
                        dstRow[x] = disparity;
                    }
                }
            }
        }
    }

    void RepairInvalidDisparitiesFromRawSgbm(Mat& filteredDisparity32f, const Mat& rawDisparity32f)
    {
        if (filteredDisparity32f.empty() || rawDisparity32f.empty() ||
            filteredDisparity32f.size() != rawDisparity32f.size())
        {
            return;
        }

        for (int y = 0; y < filteredDisparity32f.rows; ++y)
        {
            float* filteredRow = filteredDisparity32f.ptr<float>(y);
            const float* rawRow = rawDisparity32f.ptr<float>(y);
            for (int x = 0; x < filteredDisparity32f.cols; ++x)
            {
                const float filteredValue = filteredRow[x];
                const float rawValue = rawRow[x];
                if ((filteredValue <= 0.0f || !isfinite(filteredValue)) &&
                    rawValue > 0.0f && isfinite(rawValue))
                {
                    
                    
                    filteredRow[x] = rawValue;
                }
            }
        }
    }

    bool ComputeStereoSgbmDisparity(
        const Mat& referenceGray,
        const Mat& targetGray,
        const StereoSgbmParams& params,
        bool rightReference,
        Mat& disparity32f)
    {
        Ptr<StereoSGBM> matcher = CreateStereoSgbmMatcher(params, rightReference);

        Mat disparity16s;
        matcher->compute(referenceGray, targetGray, disparity16s);
        if (disparity16s.empty())
        {
            return false;
        }

        ConvertSgbmDisparity16sTo32f(disparity16s, params, rightReference, disparity32f);
        return true;
    }
}

bool CStereoMatching::Run(
    const Mat& leftRectified,
    const Mat& rightRectified,
    double focalLengthPixels,
    double baselineMillimeters,
    StereoMatchingResult& result,
    String& errorMessage) const
{
    errorMessage.clear();
    result = StereoMatchingResult();

    if (leftRectified.empty() || rightRectified.empty())
    {
        errorMessage = "Rectified stereo frames are empty.";
        return false;
    }

    if (leftRectified.size() != rightRectified.size())
    {
        errorMessage = "Left and right frame sizes do not match.";
        return false;
    }

    Mat leftGray = ConvertToGray(leftRectified);
    Mat rightGray = ConvertToGray(rightRectified);
    if (leftGray.empty() || rightGray.empty())
    {
        errorMessage = "Failed to convert frames to grayscale.";
        return false;
    }

    StereoMatchingParams params = m_params;
    params.numDisparities = max(1, min(params.numDisparities, leftGray.cols - 1));

    
    
    vector<uint64_t> leftCensus;
    vector<uint64_t> rightCensus;
    ComputeCensusTransform(leftGray, params.censusRadius, leftCensus);
    ComputeCensusTransform(rightGray, params.censusRadius, rightCensus);

    Mat leftDisparity;
    Mat rightDisparity;
    if (!ComputeCustomDisparity(leftGray, rightGray, leftCensus, rightCensus, params, -1, leftDisparity) ||
        !ComputeCustomDisparity(rightGray, leftGray, rightCensus, leftCensus, params, +1, rightDisparity))
    {
        errorMessage = "Failed to compute AD-Census CBCA SGM disparity.";
        return false;
    }

    const int lrFailCount = CrossCheckDisparities(leftDisparity, rightDisparity, params.lrConsistencyThreshold);
    FilterSpecklesInDisparity(leftDisparity, params.speckleWindowSize, params.speckleRange);
    DensifyDisparityMap(
        leftDisparity,
        params.maxHoleFillWidth,
        params.maxPropagationDistance,
        params.fillPassCount,
        params.smoothingDiameter,
        params.smoothingSigmaColor,
        params.smoothingSigmaSpace);

    FinalizeResult(leftDisparity, focalLengthPixels, baselineMillimeters, lrFailCount, result);
    return !result.disparityVis.empty() && !result.depthVis.empty();
}

bool CStereoMatching::RunStereoSgbm(
    const Mat& leftRectified,
    const Mat& rightRectified,
    double focalLengthPixels,
    double baselineMillimeters,
    StereoMatchingResult& result,
    String& errorMessage) const
{
    errorMessage.clear();
    result = StereoMatchingResult();

    if (leftRectified.empty() || rightRectified.empty())
    {
        errorMessage = "Rectified stereo frames are empty.";
        return false;
    }

    if (leftRectified.size() != rightRectified.size())
    {
        errorMessage = "Left and right frame sizes do not match.";
        return false;
    }

    Mat leftGray = ConvertToGray(leftRectified);
    Mat rightGray = ConvertToGray(rightRectified);
    if (leftGray.empty() || rightGray.empty())
    {
        errorMessage = "Failed to convert frames to grayscale.";
        return false;
    }

    StereoSgbmParams params = m_sgbmParams;
    params.numDisparities = AlignNumDisparities(params.numDisparities, leftGray.cols);
    if (params.numDisparities <= 0)
    {
        errorMessage = "Invalid SGBM disparity range.";
        return false;
    }

    
    
    
    Mat disparity32f;
    if (!ComputeStereoSgbmDisparity(leftGray, rightGray, params, false, disparity32f))
    {
        errorMessage = "StereoSGBM failed to produce disparity.";
        return false;
    }

    Mat rightDisparity32f;
    if (!ComputeStereoSgbmDisparity(rightGray, leftGray, params, true, rightDisparity32f))
    {
        errorMessage = "StereoSGBM failed to produce right-reference disparity.";
        return false;
    }

    const int lrFailCount = CrossCheckDisparities(disparity32f, rightDisparity32f, static_cast<float>(max(1, params.disp12MaxDiff)));
    FilterSpecklesInDisparity(disparity32f, params.speckleWindowSize, params.speckleRange);
    DensifyDisparityMap(
        disparity32f,
        params.maxHoleFillWidth,
        params.maxPropagationDistance,
        params.fillPassCount,
        params.smoothingDiameter,
        params.smoothingSigmaColor,
        params.smoothingSigmaSpace);

    FinalizeResult(disparity32f, focalLengthPixels, baselineMillimeters, lrFailCount, result);
    return !result.disparityVis.empty() && !result.depthVis.empty();
}

bool CStereoMatching::RunStereoSgbmWls(
    const Mat& leftRectified,
    const Mat& rightRectified,
    double focalLengthPixels,
    double baselineMillimeters,
    double lambda,
    double sigmaColor,
    StereoMatchingResult& result,
    String& errorMessage) const
{
    errorMessage.clear();
    result = StereoMatchingResult();

    if (leftRectified.empty() || rightRectified.empty())
    {
        errorMessage = "Rectified stereo frames are empty.";
        return false;
    }

    if (leftRectified.size() != rightRectified.size())
    {
        errorMessage = "Left and right frame sizes do not match.";
        return false;
    }

    Mat leftGray = ConvertToGray(leftRectified);
    Mat rightGray = ConvertToGray(rightRectified);
    if (leftGray.empty() || rightGray.empty())
    {
        errorMessage = "Failed to convert frames to grayscale.";
        return false;
    }

    StereoSgbmParams params = m_sgbmParams;
    params.numDisparities = AlignNumDisparities(params.numDisparities, leftGray.cols);
    if (params.numDisparities <= 0)
    {
        errorMessage = "Invalid SGBM disparity range.";
        return false;
    }

    
    
    Ptr<StereoSGBM> leftMatcher = CreateStereoSgbmMatcher(params, false);
    Ptr<StereoMatcher> rightMatcher = ximgproc::createRightMatcher(leftMatcher);

    Mat leftDisparity16s;
    Mat rightDisparity16s;
    leftMatcher->compute(leftGray, rightGray, leftDisparity16s);
    rightMatcher->compute(rightGray, leftGray, rightDisparity16s);
    if (leftDisparity16s.empty() || rightDisparity16s.empty())
    {
        errorMessage = "StereoSGBM WLS failed to produce raw disparities.";
        return false;
    }

    Ptr<ximgproc::DisparityWLSFilter> wlsFilter = ximgproc::createDisparityWLSFilter(leftMatcher);
    wlsFilter->setLambda(lambda);
    wlsFilter->setSigmaColor(sigmaColor);

    Mat filteredDisparity16s;
    wlsFilter->filter(leftDisparity16s, leftGray, filteredDisparity16s, rightDisparity16s);
    if (filteredDisparity16s.empty())
    {
        errorMessage = "WLS filter failed.";
        return false;
    }

    Mat rawLeftDisparity32f;
    Mat rightDisparity32f;
    ConvertSgbmDisparity16sTo32f(leftDisparity16s, params, false, rawLeftDisparity32f);
    ConvertSgbmDisparity16sTo32f(rightDisparity16s, params, true, rightDisparity32f);

    Mat disparity32f;
    ConvertSgbmDisparity16sTo32f(filteredDisparity16s, params, false, disparity32f);
    RepairInvalidDisparitiesFromRawSgbm(disparity32f, rawLeftDisparity32f);

    const int lrFailCount = CrossCheckDisparities(
        disparity32f,
        rightDisparity32f,
        static_cast<float>(max(1, params.disp12MaxDiff)));

    
    
    
    const int wlsSpeckleWindow = max(12, params.speckleWindowSize / 3);
    const int wlsSpeckleRange = max(4, params.speckleRange * 3);
    const int wlsHoleFillWidth = max(10, params.maxHoleFillWidth);
    const int wlsPropagationDistance = max(24, params.maxPropagationDistance);
    const int wlsFillPassCount = max(2, params.fillPassCount);
    const int wlsSmoothingDiameter = (lambda <= 1500.0) ? 0 : params.smoothingDiameter;

    FilterSpecklesInDisparity(disparity32f, wlsSpeckleWindow, wlsSpeckleRange);
    DensifyDisparityMap(
        disparity32f,
        wlsHoleFillWidth,
        wlsPropagationDistance,
        wlsFillPassCount,
        wlsSmoothingDiameter,
        params.smoothingSigmaColor,
        params.smoothingSigmaSpace);

    FinalizeResult(disparity32f, focalLengthPixels, baselineMillimeters, lrFailCount, result);
    return !result.disparityVis.empty() && !result.depthVis.empty();
}

