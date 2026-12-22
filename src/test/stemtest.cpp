#include <gtest/gtest.h>

#include <QtDebug>
#include <QEventLoop>
#include <QTimer>
#include "library/stemgenerator.h"
#include <tuple>

#include "sources/soundsourceffmpeg.h"
#include "sources/soundsourceproxy.cpp"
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
    StemGenerator generator(nullptr, script.fileName(), [&](const QString& file) {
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
    StemGenerator generator(nullptr, program, [&](const QString& file) {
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
