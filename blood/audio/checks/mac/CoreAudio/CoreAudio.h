// As CoreFoundation.h beside it.
#pragma once
#include <CoreFoundation/CoreFoundation.h>
typedef UInt32 AudioObjectID, AudioObjectPropertySelector, AudioObjectPropertyScope, AudioObjectPropertyElement, AudioFormatID, AudioFormatFlags;
typedef struct { AudioObjectPropertySelector mSelector; AudioObjectPropertyScope mScope; AudioObjectPropertyElement mElement; } AudioObjectPropertyAddress;
typedef struct { Float64 mSampleRate; AudioFormatID mFormatID; AudioFormatFlags mFormatFlags; UInt32 mBytesPerPacket, mFramesPerPacket, mBytesPerFrame, mChannelsPerFrame, mBitsPerChannel, mReserved; } AudioStreamBasicDescription;
typedef struct { Float64 mMinimum, mMaximum; } AudioValueRange;
typedef struct { AudioStreamBasicDescription mFormat; AudioValueRange mSampleRateRange; } AudioStreamRangedDescription;
typedef struct { UInt32 mNumberChannels, mDataByteSize; void *mData; } AudioBuffer;
typedef struct { UInt32 mNumberBuffers; AudioBuffer mBuffers[1]; } AudioBufferList;
typedef struct AudioTimeStamp AudioTimeStamp;
typedef OSStatus (*AudioDeviceIOProc)(AudioObjectID, const AudioTimeStamp *, const AudioBufferList *, const AudioTimeStamp *, AudioBufferList *, const AudioTimeStamp *, void *);
typedef AudioDeviceIOProc AudioDeviceIOProcID;
typedef OSStatus (*AudioObjectPropertyListenerProc)(AudioObjectID, UInt32, const AudioObjectPropertyAddress *, void *);
enum {
    kAudioObjectSystemObject = 1,
    kAudioObjectPropertyScopeGlobal = 'glob', kAudioObjectPropertyScopeOutput = 'outp',
    kAudioObjectPropertyName = 'lnam',
    kAudioHardwarePropertyDevices = 'dev#', kAudioHardwarePropertyDefaultOutputDevice = 'dOut',
    kAudioDevicePropertyDeviceUID = 'uid ', kAudioDevicePropertyTransportType = 'tran', kAudioDeviceTransportTypeUSB = 'usb ',
    kAudioDevicePropertyDeviceIsAlive = 'livn', kAudioDevicePropertyStreams = 'stm#', kAudioDevicePropertyHogMode = 'oink',
    kAudioDevicePropertyLatency = 'ltnc', kAudioDevicePropertySafetyOffset = 'saft', kAudioDevicePropertyBufferFrameSize = 'fsiz',
    kAudioDevicePropertyNominalSampleRate = 'nsrt',
    kAudioStreamPropertyLatency = 'ltnc', kAudioStreamPropertyVirtualFormat = 'sfmt', kAudioStreamPropertyPhysicalFormat = 'pft ',
    kAudioStreamPropertyAvailablePhysicalFormats = 'pfta',
    kAudioFormatLinearPCM = 'lpcm',
    kAudioFormatFlagIsFloat = 1, kAudioFormatFlagIsBigEndian = 2, kAudioFormatFlagIsSignedInteger = 4, kAudioFormatFlagIsPacked = 8,
    kAudioFormatFlagIsAlignedHigh = 16, kAudioFormatFlagIsNonInterleaved = 32, kAudioFormatFlagIsNonMixable = 64,
};
OSStatus AudioObjectGetPropertyDataSize(AudioObjectID, const AudioObjectPropertyAddress *, UInt32, const void *, UInt32 *);
OSStatus AudioObjectGetPropertyData(AudioObjectID, const AudioObjectPropertyAddress *, UInt32, const void *, UInt32 *, void *);
OSStatus AudioObjectSetPropertyData(AudioObjectID, const AudioObjectPropertyAddress *, UInt32, const void *, UInt32, const void *);
OSStatus AudioObjectAddPropertyListener(AudioObjectID, const AudioObjectPropertyAddress *, AudioObjectPropertyListenerProc, void *);
OSStatus AudioObjectRemovePropertyListener(AudioObjectID, const AudioObjectPropertyAddress *, AudioObjectPropertyListenerProc, void *);
OSStatus AudioDeviceCreateIOProcID(AudioObjectID, AudioDeviceIOProc, void *, AudioDeviceIOProcID *);
OSStatus AudioDeviceDestroyIOProcID(AudioObjectID, AudioDeviceIOProcID);
OSStatus AudioDeviceStart(AudioObjectID, AudioDeviceIOProcID);
OSStatus AudioDeviceStop(AudioObjectID, AudioDeviceIOProcID);
