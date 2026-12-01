#include "renderer.h"

videoRenderer::~videoRenderer() = default;

QByteArray videoRenderer::deviceName() const {
    return {};
}
