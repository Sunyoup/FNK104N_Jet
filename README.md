# FNK104N_Jet

This is an application of CubeCoders' Jet (https://github.com/CubeCoders/Jet) 3D renderring library.

## Hardware

This is desinged for Freenove's FNK104N(a.k.a. ES3C35P) board with ESP32-S3 N16R8 & ST77922 QSPI display:
https://github.com/Freenove/Freenove_ESP32_S3_Display

## Instruction

```
git clone --recursive https://github.com/Sunyoup/FNK104N_Jet.git
cd FNK104N_Jet
rm -rf components/Jet/src/JetConfig.example.hpp
cp JetConfit.hpp components/Jet/src/
idf.py flash
```

