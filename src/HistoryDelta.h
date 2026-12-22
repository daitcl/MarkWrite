#ifndef HISTORYDELTA_H
#define HISTORYDELTA_H

#include <QByteArray>
#include <QString>

namespace HistoryDelta {

// Line-oriented patch, JSON encoded. The format is deliberately textual so
// patches can be stored as ordinary immutable blobs and inspected by hand.
QByteArray makePatch(const QString &parent, const QString &target);

// Returns a null QString when the patch is malformed or does not apply to
// `parent`. On success the caller can verify the content hash from the version
// manifest as an additional integrity check.
QString applyPatch(const QString &parent, const QByteArray &patch, bool *ok = nullptr);

QString sha256Hex(const QByteArray &data);

} // namespace HistoryDelta

#endif // HISTORYDELTA_H
