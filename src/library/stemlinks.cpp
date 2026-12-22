#include "library/stemlinks.h"

#include <QSqlError>
#include <QSqlQuery>

#include "library/trackcollection.h"
#include "library/trackcollectionmanager.h"
#include "track/track.h"

namespace mixxx {

bool StemLinks::importGenerated(TrackCollectionManager* manager,
        const QString& source, const QString& output) {
    auto original = manager->getOrAddTrack(TrackRef::fromFilePath(source));
    auto stem = manager->getOrAddTrack(TrackRef::fromFilePath(output));
    return original && stem &&
            StemLinks(manager->internalCollection()->database())
                    .link(original->getId(), stem->getId());
}

bool StemLinks::initialize() const {
    // A NULL partner records an explicit unlink so rescanning respects it.
    // The trigger also works when an older Mixxx removes a library record
    // with SQLite foreign key enforcement disabled.
    QSqlQuery query(m_db);
    for (const auto* sql : {
                 "CREATE TABLE IF NOT EXISTS track_stems ("
                 "original_id INTEGER PRIMARY KEY, stem_id INTEGER UNIQUE,"
                 "CHECK(original_id <> stem_id))",
                 "CREATE TRIGGER IF NOT EXISTS track_stems_cleanup AFTER DELETE ON library "
                 "BEGIN DELETE FROM track_stems WHERE original_id=OLD.id OR stem_id=OLD.id; END",
                 "CREATE TEMP VIEW IF NOT EXISTS active_stem_links AS "
                 "SELECT ts.original_id, ts.stem_id FROM track_stems ts "
                 "JOIN library o ON o.id=ts.original_id JOIN library s ON s.id=ts.stem_id "
                 "JOIN track_locations a ON a.id=o.location JOIN track_locations b ON b.id=s.location "
                 "WHERE o.mixxx_deleted=0 AND s.mixxx_deleted=0 AND a.fs_deleted=0 AND b.fs_deleted=0"}) {
        if (!query.exec(sql)) {
            qWarning() << "Cannot initialize stem links" << query.lastError();
            return false;
        }
    }
    return true;
}

bool StemLinks::appendStatusColumn(QStringList& columns) const {
    // The temporary view belongs to the collection's database connection.
    // Keep track lists usable if extension initialization failed.
    QSqlQuery query(m_db);
    if (!query.exec("SELECT 1 FROM active_stem_links LIMIT 0")) {
        return false;
    }
    columns << "CASE WHEN lower(library.filetype) IN ('stem.mp4','stem.m4a') THEN 2 "
               "WHEN EXISTS(SELECT 1 FROM active_stem_links WHERE original_id=library.id) "
               "THEN 1 ELSE 0 END AS stem_status";
    return true;
}

bool StemLinks::link(TrackId original, TrackId stem) const {
    if (!original.isValid() || !stem.isValid() || original == stem) {
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO track_stems(original_id,stem_id) "
                  "SELECT o.id,s.id FROM library o, library s WHERE o.id=? AND s.id=? "
                  "AND NOT EXISTS (SELECT 1 FROM track_stems WHERE stem_id=o.id OR original_id=s.id) "
                  "ON CONFLICT(original_id) DO UPDATE SET stem_id=excluded.stem_id");
    query.addBindValue(original.toVariant());
    query.addBindValue(stem.toVariant());
    return query.exec() && query.numRowsAffected() == 1;
}

bool StemLinks::unlink(TrackId original) const {
    QSqlQuery query(m_db);
    query.prepare("UPDATE track_stems SET stem_id=NULL WHERE original_id=?");
    query.addBindValue(original.toVariant());
    return query.exec() && query.numRowsAffected() == 1;
}

TrackId StemLinks::lookup(TrackId original) const {
    QSqlQuery query(m_db);
    query.prepare("SELECT stem_id FROM active_stem_links WHERE original_id=?");
    query.addBindValue(original.toVariant());
    if (query.exec() && query.next()) {
        return TrackId(query.value(0));
    }
    return {};
}

bool StemLinks::discover() const {
    // Match only unambiguous pairs in the same directory. Compare full
    // paths including internal dots. The index on location bounds the search
    // to the prefix "path/base." (slash follows dot in SQLite binary order).
    QSqlQuery query(m_db);
    if (!query.exec(R"SQL(
        WITH candidates AS (
            SELECT o.id AS original, s.id AS stem
            FROM library s
            JOIN track_locations b ON b.id=s.location
            CROSS JOIN track_locations a
              ON a.location>=substr(b.location,1,length(b.location)-9)||'.'
             AND a.location<substr(b.location,1,length(b.location)-9)||'/'
             AND a.directory=b.directory
            CROSS JOIN library o ON o.location=a.id
            WHERE lower(s.filetype) IN ('stem.mp4','stem.m4a')
              AND lower(substr(b.filename,-9)) IN ('.stem.mp4','.stem.m4a')
              AND lower(o.filetype) NOT IN ('stem.mp4','stem.m4a')
              AND o.duration>0 AND abs(s.duration-o.duration)<0.1
              AND o.mixxx_deleted=0 AND s.mixxx_deleted=0
              AND a.fs_deleted=0 AND b.fs_deleted=0
              AND instr(substr(a.filename,length(b.filename)-7),'.')=0
        )
        INSERT OR IGNORE INTO track_stems(original_id,stem_id)
        SELECT original,stem FROM candidates
        WHERE original IN (SELECT original FROM candidates GROUP BY original HAVING count(*)=1)
          AND stem IN (SELECT stem FROM candidates GROUP BY stem HAVING count(*)=1)
    )SQL")) {
        qWarning() << "Cannot discover stem links" << query.lastError();
        return false;
    }
    return true;
}

} // namespace mixxx
