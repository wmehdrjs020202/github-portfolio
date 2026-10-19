# Reproduction Requirements

## C++ / MFC projects

The Visual Studio projects use Windows SDK 10.0, toolset v143, and OpenCV 4.12. Install MFC and configure the include/library paths for the local SDK installations.

| Project | Additional requirements |
| --- | --- |
| [UPC-A barcode](../projects/barcode/src/Bar_Code.sln) | Camera and UPC-A test targets |
| [Radial distortion](../projects/radial-distortion/src/Radial%20Distortion.sln) | Dot-grid input image; retain the resource folder layout |
| [Stereo inspection](../projects/stereo-inspection/docs/implementation.md) | Basler Pylon 10, MySQL client library, OpenGL, stereo camera rig, calibration data, and local Flask/MySQL service |
| OpenCM485 | Basler Pylon, MySQL client library, camera, conveyor, sorting mechanism, and reference images |
| Laser scanner | OpenGL/GLUT, camera, laser, moving stage, and motor controller software; the Python scripts import odrive |
| Image processing | Face cascade, background images, and digit-training images |
| YOLO | Darknet, CUDA libraries, dataset, and trained weights |

[Source availability](SOURCE_RELEASE_STATUS.md)

## Python experiments

Use a separate Python environment for each project. Dependency versions are not pinned.

| Project | Dependencies and inputs |
| --- | --- |
| CNN feature visualization | [PyTorch requirements](../projects/cnn-analysis/requirements-pytorch.in); MNIST |
| CNN noise experiments | [TensorFlow requirements](../projects/cnn-analysis/requirements-tensorflow.in); Fashion-MNIST |
| Bike demand | [Requirements](../projects/bike-demand/requirements.in); compatible Seoul municipal rental CSV |
| Financial time series | [Run instructions](../projects/financial-timeseries/docs/implementation.md); market CSVs |

The CNN notebooks download their datasets. Set the bike-demand input path in `get_local_rental_data()`.

## TurtleBot3

The setup used ROS 2 Jazzy, TurtleBot3 Burger, LDS-02 LiDAR, Cartographer, AMCL, Nav2, and RViz. Reproduction requires the original ROS packages, launch files, maps, final YAML settings, and maze geometry.
