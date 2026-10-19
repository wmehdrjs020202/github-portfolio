# Build and Run

## Windows applications

| Application | Solution | Main files |
| --- | --- | --- |
| Camera calibration | [Basler_Stereo.sln](../calibration/Basler_Stereo.sln) | `CalibrationCore.cpp`, `BaslerStereoCamera.cpp`, `Basler_StereoDlg.cpp` |
| Stereo inspection | [Stereo_Vision.sln](../src/Stereo_Vision.sln) | `CStereo.cpp`, `StereoMatching.cpp`, `Camera_CalibrationDlg.cpp`, `DepthGraph3D.cpp` |

The projects target Visual Studio 2022, MSVC v143, Windows SDK 10, and MFC. The x64 configurations reference OpenCV 4.12 and Basler Pylon 10. The inspection project also links OpenGL/GLU; its Debug configuration references the MySQL client library.

1. Install the C++ desktop workload, MFC, OpenCV with the required contrib modules, and Basler Pylon.
2. Open each solution and select an x64 configuration.
3. Update **C/C++ → Additional Include Directories** and **Linker → Additional Library Directories** for the local installations. Check the library names and OpenCV DLL copy paths for the selected Debug/Release configuration.
4. Make the Windows SDK OpenGL headers available to `DepthGraph3D.cpp`, which includes `gl.h` and `glu.h`. Add the SDK's `um/GL` include directory if they are not found.
5. Build the calibration and inspection applications separately. Keep the required runtime DLLs on `PATH` or beside the executables.

The repository contains source and project resources, but not SDK binaries or a ready-to-run executable. A clean build and camera run on another PC have not been verified.

## Calibration and inspection

1. Connect the two Basler cameras and keep the left/right assignment consistent.
2. Set the calibration target dimensions to match the printed board. Capture stereo pairs across different positions and angles, then detect corners and calibrate.
3. Inspect reprojection and rectification errors. Export the result as `basler_stereo_calibration.yml`.
4. Place this file beside the inspection executable or in its working directory. The loader also searches up to two parent directories.
5. Start acquisition and check rectified images. Select the custom matcher, SGBM, or SGBM + WLS path before comparing runs.
6. Register component ROIs and capture the normal-board baseline. Inspect test boards using the same camera geometry and matching settings.

Calibration files depend on the camera rig and are not included. Recalibrate after changing the camera geometry. The loader reads `left_camera_matrix`, `right_camera_matrix`, `left_distortion`, `right_distortion`, `rotation`, and `translation` from the exported file.

## Local Flask service

Use Python 3.10 or later and a local MySQL server. From `src/inspection_web`:

```powershell
py -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.in
Copy-Item .env.example .env
```

Set the MySQL connection values and a session secret in `.env`. Use a separate database for this application: the service creates and updates its inspection tables and default ROI records. If the database does not exist, the login flow can create it when the account has permission.

```powershell
.\.venv\Scripts\python.exe app.py
```

Open `http://127.0.0.1:5000`, complete the database login if prompted, and send an inspection run from MFC. Check the saved component measurements and images in the result view.

This starts Flask's local debug server. The `.env` file and uploaded inspection images are excluded from Git. Python dependency versions are not pinned.
