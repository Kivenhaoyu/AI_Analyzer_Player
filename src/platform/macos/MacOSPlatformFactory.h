#import <Foundation/Foundation.h>
#include "player/interfaces/IPlatformFactory.h"

namespace player {

class MacOSPlatformFactory : public IPlatformFactory {
public:
    MacOSPlatformFactory() = default;
    ~MacOSPlatformFactory() override = default;
    
    std::unique_ptr<IVideoDecoder> createHardwareDecoder() override;
    std::unique_ptr<IVideoRenderer> createRenderer(void* nativeView) override;
    std::unique_ptr<IAudioOutput> createAudioOutput() override;
};

} // namespace player
