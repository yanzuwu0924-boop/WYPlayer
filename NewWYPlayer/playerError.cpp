#include "playerError.h"

playerError::playerError(const QString &message) : mMessage(message.toUtf8()) {}
const char *playerError::what() const noexcept { return mMessage.constData(); }
playerError *playerError::clone() const { return new playerError(*this); }
void playerError::raise() const { throw *this; }
