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

## Parameter Tuning

In narrow passages and corners, the robot sometimes moved too close to walls or repeatedly replanned its path. I adjusted costmap resolution, inflation, driving speed, rotational sampling, path-following weights, and AMCL parameters during testing.

## Demo

[Watch the demo](https://youtu.be/OAF2tJixXlo)
