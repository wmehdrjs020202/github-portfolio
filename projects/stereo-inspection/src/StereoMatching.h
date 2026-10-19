#pragma once

#include <opencv2/opencv.hpp>

using namespace cv;
using namespace std;








struct StereoMatchingParams
{
    
    
    int minDisparity = 0;
    
    
    
    int numDisparities = 64;
    
    
    int censusRadius = 3;
    
    
    int adTruncation = 31;
    
    
    int p1 = 8;
    
    
    
    int p2 = 80;
    
    
    int sgmDirectionCount = 8;
    
    int invalidCost = 255;
    
    int costAdWeight = 1;
    
    
    
    int costCensusWeight = 2;
    
    
    
    int cbcaIterations = 1;
    
    
    
    int cbcaMaxArmLength = 5;
    
    
    int cbcaIntensityThreshold = 20;
    
    
    
    int uniquenessMargin = 10;
    
    
    float lrConsistencyThreshold = 2.5f;
    
    
    int speckleWindowSize = 60;
    int speckleRange = 2;
    
    
    int maxHoleFillWidth = 8;
    
    int maxPropagationDistance = 20;
    
    int fillPassCount = 1;
    
    
    int smoothingDiameter = 3;
    double smoothingSigmaColor = 2.0;
    double smoothingSigmaSpace = 4.0;
};



struct StereoSgbmParams
{
    int minDisparity = 0;
    int numDisparities = 64;
    int blockSize = 5;
    int uniquenessRatio = 8;
    int speckleWindowSize = 60;
    int speckleRange = 2;
    int disp12MaxDiff = 1;
    int preFilterCap = 31;
    int maxHoleFillWidth = 6;
    int maxPropagationDistance = 16;
    int fillPassCount = 1;
    int smoothingDiameter = 3;
    double smoothingSigmaColor = 2.0;
    double smoothingSigmaSpace = 4.0;
};




struct StereoMatchingMetrics
{
    
    double validPercent = 0.0;
    
    double holePercent = 0.0;
    
    
    double lrFailPercent = 0.0;
};




struct StereoMatchingResult
{
    Mat disparity32f;
    Mat disparityVis;
    Mat depth32f;
    Mat depthVis;
    StereoMatchingMetrics metrics;
};

class CStereoMatching
{
public:
    
    
    
    bool Run(
        const Mat& leftRectified,
        const Mat& rightRectified,
        double focalLengthPixels,
        double baselineMillimeters,
        StereoMatchingResult& result,
        String& errorMessage) const;

    
    
    bool RunStereoSgbm(
        const Mat& leftRectified,
        const Mat& rightRectified,
        double focalLengthPixels,
        double baselineMillimeters,
        StereoMatchingResult& result,
        String& errorMessage) const;

    
    
    bool RunStereoSgbmWls(
        const Mat& leftRectified,
        const Mat& rightRectified,
        double focalLengthPixels,
        double baselineMillimeters,
        double lambda,
        double sigmaColor,
        StereoMatchingResult& result,
        String& errorMessage) const;

    StereoMatchingParams& Params() { return m_params; }
    const StereoMatchingParams& Params() const { return m_params; }

    StereoSgbmParams& SgbmParams() { return m_sgbmParams; }
    const StereoSgbmParams& SgbmParams() const { return m_sgbmParams; }

private:
    StereoMatchingParams m_params;
    StereoSgbmParams m_sgbmParams;
};

