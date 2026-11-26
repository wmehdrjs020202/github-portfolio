# Donggeon Kim | Computer Vision

Sun Moon University, B.S. candidate in Smart Information and Communications Engineering, Expected Feb. 2027 | [한국어](README.ko.md)

## Featured Projects

| [3D PCB Inspection with Stereo Vision](projects/stereo-inspection/README.md) | [PCB Component Detection with YOLO](projects/yolo-components/README.md) |
| :--- | :--- |
| [![Stereo inspection interface showing camera inputs, a depth map and component measurements](projects/stereo-inspection/assets/inspection-preview.jpg)](projects/stereo-inspection/README.md) | [![YOLO bounding boxes and component labels on an Arduino Uno](projects/yolo-components/assets/detection-example.png)](projects/yolo-components/README.md) |
| I built a stereo camera rig and reconstructed component heights to inspect a Relay Shield PCB. | I labeled 73 board images, trained YOLO to detect nine component classes, and integrated inference into an MFC camera application. |
| **Calibration:** vertical alignment error fell from 0.9831 to 0.1172 in the reported experiment. | **Detection:** mAP50 of 0.959 on 15 test frames from the same capture session (58 training frames). |
| [Demo](https://youtu.be/ZK0_FKGwFLk), [stereo matching](projects/stereo-inspection/src/StereoMatching.cpp), [fixture models](projects/stereo-inspection/hardware/) | [Demo](projects/yolo-components/assets/videos/component-detection.mp4), [MFC inference](projects/yolo-components/src/YoloDlg.cpp), [evaluation](projects/yolo-components/evaluation/evaluate.py) |

## Selected Projects

Across two PCB inspection projects, I designed the mechanical fixtures, modeled and 3D-printed parts, and built the MFC controls for lighting and motion. I also implemented the vision algorithms and 3D reconstruction, stored inspection results in MySQL, and built the Flask web pages for reviewing them. [OpenCM485 hardware and sorting](projects/opencm-inspection/README.md#my-role), [Relay Shield 3D inspection and web interface](projects/stereo-inspection/README.md#my-role)

### [Stereo Vision-Based 3D Visual Inspection System](projects/stereo-inspection/README.md)

Team Lead, Mar. – Jun. 2026\
C++, Python, OpenCV, MFC, Basler Pylon, OpenGL, Flask, MySQL

Stereo camera calibration, disparity estimation, 3D reconstruction, and ROI-based inspection of Relay Shield components.

**Calibration:** Stereo RMS 1.1934 → 0.5237, Vertical alignment error 0.9831 → 0.1172.\
[Demo](https://youtu.be/ZK0_FKGwFLk), [Weekly presentations](projects/stereo-inspection/docs/weekly-presentations.pdf)

### [YOLO-Based Electronic Component Detection](projects/yolo-components/README.md)

Dataset annotation, training, and inference integration, Apr. – May 2026\
C++, OpenCV DNN, Darknet, MFC, CUDA-enabled GPU training

YOLO-based detection of nine electronic component classes on Arduino Uno boards.

**Dataset:** 73 labeled images across 9 classes. **Training:** 18,000 iterations, loss 0.625.

### [Automated Visual Inspection and Sorting System for OpenCM485 Boards](projects/opencm-inspection/README.md)

Team Lead, Sep. – Dec. 2025\
C++, MFC, OpenCV, Basler Pylon, Arduino, MySQL

SURF-based image registration and ROI inspection integrated with camera and sorting hardware.

**ROI localization:** 50% → 90%, 50% → 90%, 80% → 100% (10 trials per ROI).\
[Demo](https://youtu.be/JhmQTCMSNa4), [Weekly presentations](projects/opencm-inspection/docs/weekly-presentations.pdf)

### [Laser Triangulation-Based 3D Scanner](projects/laser-scanner/README.md)

Team Lead, May – Jun. 2026\
C++, Python, OpenCV, MFC, OpenGL

Laser triangulation-based 3D reconstruction and height measurement.

**Absolute error:** 0.05 mm, 0.14 mm

### [CNN Robustness and Feature Representation Analysis](projects/cnn-analysis/README.md)

CNN design, training, and analysis, Deep Learning coursework\
Python, PyTorch, TensorFlow/Keras, NumPy, Matplotlib

CNN feature visualization and noise-augmentation experiments on MNIST and Fashion-MNIST.

**Noisy test accuracy:** 50.21% → 83.58%

### [TurtleBot3 SLAM and Autonomous Navigation](projects/turtlebot-navigation/README.md)

Team Lead, May – Jun. 2026\
ROS 2 Jazzy, TurtleBot3, Cartographer, AMCL, Nav2, RViz

2D mapping and goal-based navigation in a custom maze using Cartographer, AMCL, and Nav2.

[Demo](https://youtu.be/OAF2tJixXlo)

## Additional Projects

[Image Processing](projects/image-processing/README.md), [Radial Distortion](projects/radial-distortion/README.md), [UPC-A Barcode](projects/barcode/README.md), [Financial Time-Series Forecasting](projects/financial-timeseries/README.md), [Bike Demand Classification](projects/bike-demand/README.md), [Coffee and KBO data analysis](projects/data-analysis-exercises/README.md)

## Research Experience

Undergraduate Researcher, CLab, Sun Moon University\
Sep. 2025 – Sep. 2026

Reviewed computer vision and image processing papers, implemented methods and experiments, and presented results in weekly lab meetings.

**Research interests:** Computer vision, deep learning and 3D visual perception.

## Documentation

[Source Availability](docs/SOURCE_RELEASE_STATUS.md), [Attribution](docs/ATTRIBUTION.md), [Reproducibility](docs/REPRODUCIBILITY.md)
