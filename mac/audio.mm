// Sound output through Core Audio.
#import <AudioToolbox/AudioToolbox.h>
#include "audio.h"

static AudioQueueRef queue;

static void fill(void *user, AudioQueueRef q, AudioQueueBufferRef buf) {
    Emu *emu = static_cast<Emu *>(user);
    int n = int(buf->mAudioDataBytesCapacity / (2 * sizeof(float)));
    emu->readAudio(static_cast<float *>(buf->mAudioData), n);
    buf->mAudioDataByteSize = UInt32(n * 2 * sizeof(float));
    AudioQueueEnqueueBuffer(q, buf, 0, nullptr);
}

bool startAudio(Emu &emu) {
    AudioStreamBasicDescription f = {};
    f.mSampleRate = Emu::Rate;
    f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    f.mBytesPerPacket = f.mBytesPerFrame = 2 * sizeof(float);
    f.mFramesPerPacket = 1;
    f.mChannelsPerFrame = 2;
    f.mBitsPerChannel = 32;
    // With no run loop given, the queue calls back on a thread of its own.
    if (AudioQueueNewOutput(&f, fill, &emu, nullptr, nullptr, 0, &queue) != noErr) return false;
    for (int i = 0; i < 3; i++) {
        AudioQueueBufferRef b;
        if (AudioQueueAllocateBuffer(queue, 512 * 2 * sizeof(float), &b) != noErr) return false;
        fill(&emu, queue, b);
    }
    return AudioQueueStart(queue, nullptr) == noErr;
}

void stopAudio() {
    if (queue) AudioQueueDispose(queue, true);
    queue = nullptr;
}
