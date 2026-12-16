# Phragmaster

VST3 de mastering par Phragma : **CHARACTER** (densité / saturation signature au-dessus de la coupure, attaques préservées, sans intermodulation du bas) et **LOW FOCUS** (mono sous la coupure + contrôle du sub à phase linéaire). Pensé pour la hi-tech, en tête de chaîne de master avant clipper et limiteur.

- Moteur : `Source/MasterEngine.h` (sans JUCE). Séparation exacte par FIR à phase linéaire (FFT), saturation ×4 calculée en résidu.
- Tests : `Tests/EngineTests.cpp`, `Tests/PluginTests.cpp`. Outil de calibrage : `Tools/render.cpp`.
- Build : `cmake -S . -B build -DPHRAGMASTER_BUILD_TESTS=ON && cmake --build build --config Release`.
