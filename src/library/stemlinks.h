#pragma once

#include <QSqlDatabase>

#include "track/trackid.h"

class TrackCollectionManager;

namespace mixxx {

// Extension of the existing library. Never claim an upstream schema revision.
class StemLinks {
  public:
    explicit StemLinks(QSqlDatabase database) : m_db(std::move(database)) {}
    static bool importGenerated(TrackCollectionManager* manager,
            const QString& source, const QString& output);
    bool initialize() const;
    bool discover() const;
    bool appendStatusColumn(QStringList& columns) const;
    bool link(TrackId original, TrackId stem) const;
    bool unlink(TrackId original) const;
    TrackId lookup(TrackId original) const;

  private:
    QSqlDatabase m_db;
};

} // namespace mixxx
