#include <gtest/gtest.h>

#include <QEventLoop>
#include <QTimer>
#include <QtDebug>
#include <tuple>

#include "database/schemamanager.h"
#include "library/basetrackcache.h"
#include "library/librarytablemodel.h"
#include "library/playlisttablemodel.h"
#include "library/stemgenerator.h"
#include "library/trackset/crate/crate.h"
#include "library/trackset/crate/cratetablemodel.h"
#include "library/stemlinks.h"
#include "library/tabledelegates/stemstatusdelegate.h"
#include <QTableView>
#include "sources/soundsourceffmpeg.h"
#include "sources/soundsourceproxy.cpp"
#include "test/librarytest.h"
#include "test/mixxxtest.h"
#include "track/track.h"
#include "util/samplebuffer.h"

using namespace mixxx;

namespace {

const std::vector<std::string> supportedCodecs = {
        "AAC_256kbps_VBR",
        "ALAC_24bit"};

const QList<QString> kStemFiles = {
        "01-drum.wav",
        "02-bass.wav",
        "03-melody.wav",
        "04-vocal.wav",
};

// This could probably also be done with test Params like supportedCodecs
struct StemFileInfo {
    QString dir;
    QString title;
};

static const std::array<StemFileInfo, 2> kStemFileInfos = {
        StemFileInfo{QStringLiteral("stem01"), QStringLiteral("sin")},
        StemFileInfo{QStringLiteral("stem02"), QStringLiteral("trance")}};

// must be a std::tuple for std::combine in INSTANTIATE_TEST_SUITE_P
using StemParam = std::tuple<std::string, StemFileInfo>;

class StemFixture : public MixxxTest, public ::testing::WithParamInterface<StemParam> {
  protected:
    void SetUp() override {
        ASSERT_TRUE(SoundSourceProxy::isFileTypeSupported("stem.mp4") ||
                SoundSourceProxy::registerProviders());
    }

    QString GetStemFilePath() {
        const auto& [codec, info] = GetParam();
        return getTestDir().filePath(getTestDir()
                        .filePath("stems/%1/%2_%3.stem.mp4")
                        .arg(info.dir,
                                info.title,
                                QString::fromStdString(codec)));
    }
};

using ShortStemTest = MixxxTest;

TEST_F(ShortStemTest, PadShortStemWithSilence) {
    constexpr SINT kShortStemEnd = 4410;
    const QUrl url = QUrl::fromLocalFile(
            getTestDir().filePath("stems/short-second-stem.stem.mp4"));
    for (const auto channels : {audio::ChannelCount::stereo(), audio::ChannelCount::stem()}) {
        SoundSourceSTEM source(url);
        AudioSource::OpenParams config;
        config.setChannelCount(channels);
        ASSERT_EQ(source.open(AudioSource::OpenMode::Strict, config),
                AudioSource::OpenResult::Succeeded);

        for (const SINT start : {kShortStemEnd - 4, kShortStemEnd + 4}) {
            constexpr SINT kFrames = 8;
            SampleBuffer buffer(kFrames * channels);
            const auto range = IndexRange::forward(start, kFrames);
            const auto decoded = source.readSampleFrames(WritableSampleFrames(
                    range, SampleBuffer::WritableSlice(buffer)));
            ASSERT_EQ(decoded.frameIndexRange(), range);
            ASSERT_EQ(decoded.readableLength(), buffer.size());

            for (SINT frame = 0; frame < kFrames; ++frame) {
                const auto* samples = decoded.readableData(frame * channels);
                const float secondStem = start + frame < kShortStemEnd ? 0.125f : 0.0f;
                if (channels == audio::ChannelCount::stereo()) {
                    EXPECT_FLOAT_EQ(samples[0], 0.625f + secondStem);
                    EXPECT_FLOAT_EQ(samples[1], 0.625f + secondStem);
                } else {
                    EXPECT_FLOAT_EQ(samples[0], 0.25f);
                    EXPECT_FLOAT_EQ(samples[1], 0.25f);
                    EXPECT_FLOAT_EQ(samples[2], secondStem);
                    EXPECT_FLOAT_EQ(samples[3], secondStem);
                    EXPECT_FLOAT_EQ(samples[4], 0.125f);
                    EXPECT_FLOAT_EQ(samples[5], 0.125f);
                    EXPECT_FLOAT_EQ(samples[6], 0.25f);
                    EXPECT_FLOAT_EQ(samples[7], 0.25f);
                }
            }
        }
    }
}

TEST_P(StemFixture, FetchStemInfo) {
    auto sourceStemPath = GetStemFilePath();
    TrackPointer pTrack(Track::newTemporary(sourceStemPath));

    mixxx::AudioSource::OpenParams config;
    config.setChannelCount(mixxx::audio::ChannelCount(2));

    ASSERT_NE(SoundSourceProxy(pTrack).openAudioSource(config), nullptr);

    auto stemInfo = pTrack->getStemInfo();
    ASSERT_EQ(stemInfo.size(), 4);
    ASSERT_EQ(stemInfo.at(0), StemInfo("Drums", QColor(0xfd, 0x4a, 0x4a)));  // #fd4a4a
    ASSERT_EQ(stemInfo.at(1), StemInfo("Bass", QColor(0xff, 0xff, 0x00)));   // #ffff00
    ASSERT_EQ(stemInfo.at(2), StemInfo("Synths", QColor(0x00, 0xe8, 0xe8))); // #00e8e8
    ASSERT_EQ(stemInfo.at(3), StemInfo("Vox", QColor(0xad, 0x65, 0xff)));    // #ad65ff
}

TEST_P(StemFixture, FetchStemEmptyInfo) {
    TrackPointer pTrack(Track::newTemporary(
            getTestDir().filePath("stems/stem01/test_missing_stem_details.stem.mp4")));

    mixxx::AudioSource::OpenParams config;
    config.setChannelCount(mixxx::audio::ChannelCount(2));

    ASSERT_NE(SoundSourceProxy(pTrack).openAudioSource(config), nullptr);

    auto stemInfo = pTrack->getStemInfo();
    ASSERT_EQ(stemInfo.size(), 4);
    ASSERT_EQ(stemInfo.at(0), StemInfo("Stem #1", QColor(0x00, 0x9E, 0x73)));
    ASSERT_EQ(stemInfo.at(1), StemInfo("Stem #2", QColor(0xD5, 0x5E, 0x00)));
    ASSERT_EQ(stemInfo.at(2), StemInfo("Stem #3", QColor(0xCC, 0x79, 0xA7)));
    ASSERT_EQ(stemInfo.at(3), StemInfo("Stem #4", QColor(0x56, 0xB4, 0xE9)));
}

TEST_P(StemFixture, ReadMainMix) {
    const auto& [codec, info] = GetParam();
    SoundSourceFFmpeg sourceMainMix(QUrl::fromLocalFile(getTestDir()
                    .filePath("stems/%1/%2_mainmix.wav")
                    .arg(info.dir, info.title)));
    auto sourceStemPath = GetStemFilePath();
    SoundSourceSTEM sourceStem(QUrl::fromLocalFile(sourceStemPath));

    mixxx::AudioSource::OpenParams config;
    config.setChannelCount(mixxx::audio::ChannelCount(2));

    ASSERT_EQ(sourceMainMix.open(AudioSource::OpenMode::Strict, config),
            AudioSource::OpenResult::Succeeded);
    ASSERT_EQ(sourceStem.open(AudioSource::OpenMode::Strict, config),
            AudioSource::OpenResult::Succeeded);

    ASSERT_EQ(sourceMainMix.getSignalInfo(), sourceStem.getSignalInfo());

    SampleBuffer buffer1(1024), buffer2(1024);
    ASSERT_EQ(sourceMainMix.readSampleFrames(WritableSampleFrames(
                                                     IndexRange::between(
                                                             0,
                                                             512),
                                                     SampleBuffer::WritableSlice(
                                                             buffer1.data(),
                                                             buffer1.size())))
                      .readableLength(),
            buffer1.size());
    ASSERT_EQ(sourceStem.readSampleFrames(WritableSampleFrames(
                                                  IndexRange::between(
                                                          0,
                                                          512),
                                                  SampleBuffer::WritableSlice(
                                                          buffer2.data(),
                                                          buffer2.size())))
                      .readableLength(),
            buffer2.size());
    EXPECT_TRUE(0 == std::memcmp(buffer1.data(), buffer1.data(), sizeof(buffer1)));
}

TEST_P(StemFixture, ReadEachStem) {
    int stemIdx = 0;
    const auto& [codec, info] = GetParam();
    for (auto& stem : kStemFiles) {
        SoundSourceFFmpeg sourceStandaloneStem(
                QUrl::fromLocalFile(getTestDir().filePath("stems/%1/" + stem).arg(info.dir)));

        auto sourceStemPath = GetStemFilePath();
        SoundSourceFFmpeg sourceStem(QUrl::fromLocalFile(sourceStemPath), stemIdx++);

        mixxx::AudioSource::OpenParams config;
        config.setChannelCount(mixxx::audio::ChannelCount(2));

        ASSERT_EQ(sourceStandaloneStem.open(AudioSource::OpenMode::Strict, config),
                AudioSource::OpenResult::Succeeded);
        ASSERT_EQ(sourceStem.open(AudioSource::OpenMode::Strict, config),
                AudioSource::OpenResult::Succeeded);

        ASSERT_EQ(sourceStandaloneStem.getSignalInfo(), sourceStem.getSignalInfo());

        SampleBuffer buffer1(1024), buffer2(1024);
        ASSERT_EQ(sourceStandaloneStem.readSampleFrames(WritableSampleFrames(
                                                                IndexRange::between(
                                                                        0,
                                                                        512),
                                                                SampleBuffer::WritableSlice(
                                                                        buffer1.data(),
                                                                        buffer1.size())))
                          .readableLength(),
                buffer1.size());
        ASSERT_EQ(sourceStem.readSampleFrames(WritableSampleFrames(
                                                      IndexRange::between(
                                                              0,
                                                              512),
                                                      SampleBuffer::WritableSlice(
                                                              buffer2.data(),
                                                              buffer2.size())))
                          .readableLength(),
                buffer2.size());
        EXPECT_TRUE(0 == std::memcmp(buffer1.data(), buffer1.data(), sizeof(buffer1)));
    }
}

TEST_P(StemFixture, OpenStem) {
    auto sourceStemPath = GetStemFilePath();
    SoundSourceSTEM sourceStem(QUrl::fromLocalFile(sourceStemPath));

    mixxx::AudioSource::OpenParams config;
    config.setChannelCount(mixxx::audio::ChannelCount(8));
    ASSERT_EQ(sourceStem.open(AudioSource::OpenMode::Strict, config),
            AudioSource::OpenResult::Succeeded);

    ASSERT_EQ(mixxx::audio::SignalInfo(mixxx::audio::ChannelCount::stem(),
                      mixxx::audio::SampleRate(44100)),
            sourceStem.getSignalInfo());
}

INSTANTIATE_TEST_SUITE_P(
        StemTest,
        StemFixture,
        ::testing::Combine(
                ::testing::ValuesIn(supportedCodecs),
                ::testing::ValuesIn(kStemFileInfos)),
        [](const testing::TestParamInfo<StemFixture::ParamType>& info) {
            return std::get<0>(info.param) + "_" +
                    std::get<1>(info.param).title.toStdString();
        });

} // namespace

#ifdef Q_OS_UNIX
TEST_F(MixxxTest, StemGenerationBatch) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QString source = directory.filePath("Artist - Song.v2.wav");
    const QString target = directory.filePath("Artist - Song.v2.stem.mp4");
    ASSERT_TRUE(QFile::copy(getTestDir().filePath("stems/stem01/sin_ALAC_24bit.stem.mp4"), source));
    QFile script(directory.filePath("fake stemgen"));
    ASSERT_TRUE(script.open(QIODevice::WriteOnly));
    script.write(R"(#!/bin/sh
[ "$1" = generate ] || exit 1
[ "$4 $5 $6 $7 $8 $9" = "--model htdemucs_ft --shifts 5 --device cuda" ] || exit 2
cp "$2" "$3/result.stem.mp4"
)");
    script.close();
    ASSERT_TRUE(script.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
    QStringList imported;
    StemGenerator generator(nullptr, script.fileName(), [&](const QString&, const QString& file) {
        imported.append(file);
        return true;
    });
    QEventLoop loop;
    int count = -1;
    QStringList errors;
    QObject::connect(&generator, &StemGenerator::finished, &loop,
            [&](int n, const QStringList& messages) {
                count = n;
                errors = messages;
                loop.quit();
            });
    QTimer::singleShot(10000, &loop, &QEventLoop::quit);
    generator.start({directory.filePath("missing.wav"), source, source, target},
            StemGenerator::Quality::Best, true);
    loop.exec();
    EXPECT_EQ(1, count);
    EXPECT_EQ(2, errors.size());
    EXPECT_EQ(QStringList{target}, imported);
    EXPECT_EQ(QFileInfo(source).size(), QFileInfo(target).size());
}
#endif

TEST_F(MixxxTest, StemGenerationCuda) {
    if (!qEnvironmentVariableIsSet("MIXXX_TEST_STEMGEN_CUDA")) {
        GTEST_SKIP() << "Requires stemgen, CUDA and the htdemucs model";
    }
    const auto program = StemGenerator::findProgram(true);
    ASSERT_FALSE(program.isEmpty());
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QString source = directory.filePath("Trance Test.wav");
    ASSERT_TRUE(QFile::copy(getTestDir().filePath("stems/stem02/trance_mainmix.wav"), source));
    QString output;
    StemGenerator generator(nullptr, program, [&](const QString&, const QString& file) {
        output = file;
        return true;
    });
    QEventLoop loop;
    int count = -1;
    QObject::connect(&generator, &StemGenerator::finished, &loop,
            [&](int n, const QStringList& errors) {
                EXPECT_TRUE(errors.isEmpty()) << errors.join("\n").toStdString();
                count = n;
                loop.quit();
            });
    QTimer::singleShot(180000, &loop, &QEventLoop::quit);
    generator.start({source}, StemGenerator::Quality::Fast, true);
    loop.exec();
    ASSERT_EQ(1, count);
    SoundSourceSTEM stem(QUrl::fromLocalFile(output));
    AudioSource::OpenParams config;
    config.setChannelCount(audio::ChannelCount::stem());
    ASSERT_EQ(stem.open(AudioSource::OpenMode::Strict, config),
            AudioSource::OpenResult::Succeeded);
    SampleBuffer buffer(4096 * 8);
    auto decoded = stem.readSampleFrames(WritableSampleFrames(
            IndexRange::forward(44100, 4096), SampleBuffer::WritableSlice(buffer)));
    EXPECT_EQ(decoded.readableLength(), buffer.size());
}

TEST_F(LibraryTest, StemLinksCompatibility) {
    auto db = internalCollection()->database();
    const StemLinks links(db);
    ASSERT_TRUE(links.initialize());
    QSqlQuery query(db);
    ASSERT_TRUE(query.exec("INSERT INTO track_locations(id,location,directory,filename,fs_deleted) VALUES "
                           "(101,'/test/Song.v2.wav','/test/','Song.v2.wav',0),"
                           "(102,'/test/Song.v2.stem.mp4','/test/','Song.v2.stem.mp4',0),"
                           "(103,'/test/Song.v2.mp3','/test/','Song.v2.mp3',0)"));
    ASSERT_TRUE(query.exec("INSERT INTO library(id,location,duration,filetype,mixxx_deleted) VALUES "
                           "(101,101,12.8,'wav',0),(102,102,12.8,'stem.mp4',0),(103,103,12.8,'mp3',0)"));
    const TrackId original(QVariant(101));
    const TrackId stem(QVariant(102));
    ASSERT_TRUE(links.discover());
    EXPECT_FALSE(links.lookup(original).isValid());
    ASSERT_TRUE(query.exec("UPDATE library SET duration=50 WHERE id=103"));
    ASSERT_TRUE(links.discover());
    EXPECT_EQ(stem, links.lookup(original));
    EXPECT_FALSE(links.link(TrackId(QVariant(103)), stem));
    EXPECT_FALSE(links.link(original, original));
    EXPECT_TRUE(links.unlink(original));
    ASSERT_TRUE(links.discover());
    EXPECT_FALSE(links.lookup(original).isValid());
    ASSERT_TRUE(links.link(original, stem));
    ASSERT_TRUE(query.exec("UPDATE track_locations SET fs_deleted=1 WHERE id=102"));
    EXPECT_FALSE(links.lookup(original).isValid());
    ASSERT_TRUE(query.exec("UPDATE track_locations SET fs_deleted=0 WHERE id=102"));
    EXPECT_EQ(stem, links.lookup(original));
    EXPECT_EQ(39, SchemaManager(db).readCurrentVersion());
    EXPECT_TRUE(MixxxDb::initDatabaseSchema(db, 39));
    ASSERT_TRUE(query.exec("SELECT count(*) FROM library"));
    ASSERT_TRUE(query.next());
    EXPECT_EQ(3, query.value(0).toInt());
    auto cache = QSharedPointer<BaseTrackCache>::create(internalCollection(),
            QString("library"), QString("id"), QStringList{"id", "artist", "title"},
            QStringList{"artist"}, true);
    internalCollection()->connectTrackSource(cache);
    cache->buildIndex();
    {
        LibraryTableModel model(nullptr, trackCollectionManager(), "StemLinkTest");
        model.select();
        EXPECT_EQ(2, model.rowCount());
        const int column = model.fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_STEMS);
        EXPECT_GE(column, 0);
        EXPECT_FALSE(model.isColumnHiddenByDefault(column));
        int linkedRows = 0;
        for (int i = 0; i < model.rowCount(); ++i) {
            if (!model.index(i, column).data().toString().isEmpty()) {
                ++linkedRows;
            }
        }
        EXPECT_EQ(1, linkedRows);

        auto& dao = internalCollection()->getPlaylistDAO();
        const int playlistId = dao.createPlaylist("Stem versions");
        EXPECT_TRUE(dao.appendTracksToPlaylist({original, stem, original}, playlistId));
        PlaylistTableModel playlist(nullptr, trackCollectionManager(), "StemPlaylistTest");
        playlist.selectPlaylist(playlistId);
        Crate crate;
        crate.setName("Stem versions");
        CrateId crateId;
        EXPECT_TRUE(internalCollection()->insertCrate(crate, &crateId));
        EXPECT_TRUE(internalCollection()->addCrateTracks(crateId, {original, stem}));
        CrateTableModel crateModel(nullptr, trackCollectionManager());
        crateModel.selectCrate(crateId);

        QTableView view;
        StemStatusDelegate delegate(&view);
        const auto renderStatus = [&](const QModelIndex& index) {
            QImage image(60, 22, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QStyleOptionViewItem option;
            option.rect = image.rect();
            QPainter painter(&image);
            delegate.paintItem(&painter, option, index);
            painter.end();
            return image;
        };
        const auto checkStatus = [&](TrackSetTableModel& list, bool linked) {
            list.select();
            const int status = list.fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_STEMS);
            ASSERT_GE(status, 0);
            EXPECT_FALSE(list.isColumnInternal(status));
            EXPECT_FALSE(list.isColumnHiddenByDefault(status));
            for (int row = 0; row < list.rowCount(); ++row) {
                const auto index = list.index(row, status);
                const bool isStem = list.getTrackId(index) == stem;
                EXPECT_EQ(index.data().toString(), isStem ? QString("Stem file")
                                                         : linked ? QString("Linked") : QString());
            }
        };
        checkStatus(playlist, true);
        checkStatus(crateModel, true);
        EXPECT_EQ(3, playlist.rowCount());
        EXPECT_EQ(2, crateModel.rowCount());
        const int statusColumn = playlist.fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_STEMS);
        const auto chain = renderStatus(playlist.index(0, statusColumn));
        const auto waveform = renderStatus(playlist.index(1, statusColumn));
        EXPECT_NE(chain, waveform);
        EXPECT_TRUE(links.unlink(original));
        checkStatus(playlist, false);
        const auto empty = renderStatus(playlist.index(0, statusColumn));
        EXPECT_NE(chain, empty);
        EXPECT_NE(waveform, empty);
        EXPECT_EQ(waveform, renderStatus(playlist.index(1, statusColumn)));
        checkStatus(crateModel, false);
        EXPECT_EQ(3, playlist.rowCount());
        EXPECT_EQ(2, crateModel.rowCount());
        EXPECT_EQ(original, playlist.getTrackId(playlist.index(0, 0)));
        EXPECT_EQ(stem, playlist.getTrackId(playlist.index(1, 0)));
        EXPECT_EQ(original, playlist.getTrackId(playlist.index(2, 0)));
        model.select();
        EXPECT_EQ(3, model.rowCount());
    }
    internalCollection()->disconnectTrackSource();
    ASSERT_TRUE(links.link(original, stem));
    ASSERT_TRUE(query.exec("DELETE FROM library WHERE id=102"));
    ASSERT_TRUE(query.exec("SELECT count(*) FROM track_stems"));
    ASSERT_TRUE(query.next());
    EXPECT_EQ(0, query.value(0).toInt());
}

TEST_F(LibraryTest, StemLinksGeneratedImport) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QString source = directory.filePath("Trance Test.wav");
    const QString output = directory.filePath("Trance Test.stem.mp4");
    ASSERT_TRUE(QFile::copy(getTestDir().filePath("stems/stem02/trance_mainmix.wav"), source));
    ASSERT_TRUE(QFile::copy(getTestDir().filePath("stems/stem02/trance_ALAC_24bit.stem.mp4"), output));
    ASSERT_TRUE(StemLinks::importGenerated(trackCollectionManager(), source, output));
    const auto original = getOrAddTrackByLocation(source);
    const auto stem = getOrAddTrackByLocation(output);
    ASSERT_TRUE(original);
    ASSERT_TRUE(stem);
    const StemLinks links(internalCollection()->database());
    EXPECT_EQ(stem->getId(), links.lookup(original->getId()));
    EXPECT_TRUE(links.unlink(original->getId()));
    EXPECT_TRUE(QFileInfo::exists(output));
    EXPECT_TRUE(QFileInfo::exists(source));
}
