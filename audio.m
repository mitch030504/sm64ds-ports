// only opens the sound, as Apple's documentation does it: does this machine's simulator do that at all?
#include <AudioToolbox/AudioToolbox.h>
#import <AVFAudio/AVFAudio.h>
#include <stdio.h>
#include <unistd.h>
static int g_n;
static OSStatus data(void *x, AudioUnitRenderActionFlags *f, const AudioTimeStamp *t, UInt32 b, UInt32 n, AudioBufferList *to) { ++g_n; for (UInt32 i = 0; i < to->mNumberBuffers; ++i) memset(to->mBuffers[i].mData, 0, to->mBuffers[i].mDataByteSize); return 0; }
int main(int n, char **a)
{
    if (n > 1) { NSError *e = nil; AVAudioSession *s = AVAudioSession.sharedInstance; printf("category %d\n", [s setCategory:AVAudioSessionCategoryPlayback error:&e]); fflush(stdout); printf("active %d %s\n", [s setActive:YES error:&e], e.description.UTF8String ?: ""); fflush(stdout); }
    AudioComponentDescription w = {kAudioUnitType_Output, kAudioUnitSubType_RemoteIO, kAudioUnitManufacturer_Apple, 0, 0}; AudioUnit u; AURenderCallbackStruct c = {data, 0};
    printf("new %d\n", (int)AudioComponentInstanceNew(AudioComponentFindNext(0, &w), &u)); fflush(stdout);
    printf("callback %d\n", (int)AudioUnitSetProperty(u, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &c, sizeof c)); fflush(stdout);
    printf("initialize %d\n", (int)AudioUnitInitialize(u)); fflush(stdout);
    printf("start %d\n", (int)AudioOutputUnitStart(u)); fflush(stdout);
    sleep(2); printf("asked for sound %d times\n", g_n); return 0;
}
