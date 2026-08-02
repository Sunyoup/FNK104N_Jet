# FNK104N_Jet

This is an application of CubeCoders' Jet (https://github.com/CubeCoders/Jet) 3D renderring library.

## Hardware

This is desinged for Freenove's FNK0104N(a.k.a. ES3C35P) board with ESP32-S3 N16R8 & ST77922 QSPI display:
https://github.com/Freenove/Freenove_ESP32_S3_Display

## Features

- 3D objects(plane, cube, sphere) are rotating.
- The camera viewpoint can be moved using touch and drag.
- Object magnification can be changed using 2 finger touch.


## Instruction

This is tested with ESP-IDF v5.5.3 .

```
git clone --recursive https://github.com/Sunyoup/FNK104N_Jet.git
cd FNK104N_Jet
rm -rf components/Jet/src/JetConfig.example.hpp
cp JetConfig.hpp components/Jet/src/
idf.py menuconfig
idf.py flash monitor
```

