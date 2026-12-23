#pragma once

//   Move to the PCM data of a WAV file and get its length in bytes.
//   false : not a WAV file in CD format (44.1kHz, 16bit, stereo, PCM)
bool OpenWaveData(HANDLE hFile, DWORD &DataSize);
