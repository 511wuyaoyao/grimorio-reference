#pragma once
#include <wrl.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <cstring>
#include <QElapsedTimer>

// Web Audio always supplies stereo S16 at 48 kHz. Let the shared Windows
// engine convert to the endpoint mix, without a second Qt/MF resampler.
struct WebAudioSink {
    Microsoft::WRL::ComPtr<IAudioClient> client;
    Microsoft::WRL::ComPtr<IAudioRenderClient> writer;
    UINT32 capacity=0;
    bool started=false, silent=true;
    QElapsedTimer blocked;
    qint64 frames=0;
    bool open() {
        Microsoft::WRL::ComPtr<IMMDeviceEnumerator> devices;
        Microsoft::WRL::ComPtr<IMMDevice> device;
        WAVEFORMATEX format{WAVE_FORMAT_PCM,2,48000,192000,4,16,0};
        return SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,
                   CLSCTX_ALL,IID_PPV_ARGS(&devices)))
            && SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender,eMultimedia,&device))
            && SUCCEEDED(device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,
                   reinterpret_cast<void**>(client.GetAddressOf())))
            && SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                   AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                   1100000,0,&format,nullptr))
            && SUCCEEDED(client->GetBufferSize(&capacity))
            && SUCCEEDED(client->GetService(IID_PPV_ARGS(&writer)));
    }
    void stop() {
        if(started) {
            client->Stop();
            client->Reset();
            started=false;
        }
        blocked.invalidate();
    }
    ~WebAudioSink(){stop();}
    void setVolume(int volume) {
        silent=!volume;
        if(silent) stop();
    }
    qint64 processedUSecs() const {
        UINT32 pending=0;
        client->GetCurrentPadding(&pending);
        return (frames-pending)*1000000/48000;
    }
    int write(const char *bytes, int size) {
        UINT32 pending=0;
        if(FAILED(client->GetCurrentPadding(&pending)) || pending>capacity) return -1;
        const auto n=qMin(capacity-pending,UINT32(size/4));
        if(!n) {
            if(!blocked.isValid()) blocked.start();
            return blocked.elapsed()>500 ? -1 : 0;
        }
        blocked.invalidate();
        BYTE *dst=nullptr;
        if(FAILED(writer->GetBuffer(n,&dst))) return -1;
        std::memcpy(dst,bytes,n*4);
        if(FAILED(writer->ReleaseBuffer(n,silent ? AUDCLNT_BUFFERFLAGS_SILENT : 0))) return -1;
        if(!started && FAILED(client->Start())) return -1;
        started=true;
        frames+=n;
        return n*4;
    }
};
