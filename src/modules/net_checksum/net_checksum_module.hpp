#pragma once

#include "module.hpp"

namespace modloader {

// Allows custom tracks and loose-file mods in Multiplayer sessions (Outbreak, Joyride,
// Transporter, Invasion, etc.) without CSManager/NetPlayerChecksum kicking players when
// pressing Ready on the pre-race setup screen.
class NetChecksumModule : public IModule {
public:
    static NetChecksumModule& Instance() {
        static NetChecksumModule instance;
        return instance;
    }

    const char* GetName() const override { return "NetChecksum"; }
    const char* GetVersion() const override { return "1.0.0"; }

    bool Initialize() override;
    void Shutdown() override;

private:
    NetChecksumModule() = default;
    ~NetChecksumModule() override = default;
};

} // namespace modloader
