# TurtleBot3 SLAM and Autonomous Navigation

Embedded Programming Project · Team Lead, 2-member team\
May 2026 – Jun. 2026

ROS 2 Jazzy, TurtleBot3 Burger, Cartographer, Nav2, AMCL, RViz, LDS-02 LiDAR

## Overview

Our team built a maze environment for SLAM and autonomous navigation with a TurtleBot3 Burger and LDS-02 LiDAR.

## My Role

- Custom maze environment and TurtleBot3/LDS-02 setup
- Cartographer mapping, AMCL localization, and Nav2 configuration
- Navigation parameter tuning and RViz-based testing and analysis

## Mapping and Navigation

LDS-02 LiDAR → Cartographer → 2D Occupancy Map → AMCL Localization → Nav2 Goal Navigation

### Mapping

The robot scans a maze built from foam board. Cartographer combines LiDAR observations with robot motion to build a 2D occupancy map. RViz is used to inspect the map and the robot's estimated pose.

### Goal Navigation

The saved map is loaded for navigation. AMCL estimates the robot pose on this map, and Nav2 computes a route to the selected goal while the local controller reacts to nearby obstacles.

The physical maze measures approximately 122 × 91 cm, with a minimum passage width of 32 cm. The setup uses a Raspberry Pi on the robot and a remote PC running Ubuntu 24.04.

## Parameter Tuning

In narrow passages and corners, the robot sometimes moved too close to walls or repeatedly replanned its path. I adjusted costmap resolution, inflation, driving speed, rotational sampling, path-following weights, and AMCL parameters during testing.

| Observed behavior | Parameters adjusted |
| --- | --- |
| Robot approached walls or stopped in narrow passages | Costmap resolution and obstacle inflation |
| Local motion departed from the intended global route | Path-following weights |
| Late turns and repeated replanning at corners | Driving speed and rotational sampling |
| Pose correction during movement | AMCL update parameters |

![Navigation map and goal path](assets/navigation-result.png)

## Demo

[Watch the demo](https://youtu.be/OAF2tJixXlo)

## Presentation

[Presentation PDF](docs/presentation.pdf)
