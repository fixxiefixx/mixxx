#include "library/stemgenerator.h"

#include <QDir>
#include <QStandardPaths>
#include <QTimer>

#include "moc_stemgenerator.cpp"
#include "track/steminfoimporter.h"

namespace mixxx {

QString StemGenerator::findProgram(bool cuda) {
    // Separate CPU and CUDA installations may expose a dedicated launcher.
    if (cuda) {
        const auto gpu = QStandardPaths::findExecutable("stemgen-gpu");
        if (!gpu.isEmpty()) {
            return gpu;
        }
    }
    return QStandardPaths::findExecutable("stemgen");
}

StemGenerator::StemGenerator(QObject* parent, QString program, Import importTrack)
        : QObject(parent),
          m_program(std::move(program)),
          m_import(std::move(importTrack)) {
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_process, &QProcess::readyRead, this, [this] {
        m_log.append(m_process.readAll());
        m_log = m_log.right(2048);
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            complete(m_process.errorString());
        }
    });
    connect(&m_process, &QProcess::finished, this, &StemGenerator::processFinished);
}

void StemGenerator::start(QStringList files, Quality quality, bool cuda) {
    files.removeDuplicates();
    m_files = std::move(files);
    m_options = {"--model", quality == Quality::Fast ? "htdemucs" : "htdemucs_ft", "--shifts", quality == Quality::Best ? "5" : "1", "--device", cuda ? "cuda" : "cpu"};
    next();
}

void StemGenerator::cancel() {
    m_canceled = true;
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
    }
}

void StemGenerator::next() {
    if (m_canceled || m_index == m_files.size()) {
        emit finished(m_index - m_errors.size(), m_errors);
        return;
    }
    const QFileInfo source(m_files.at(m_index));
    emit progress(m_index, source.fileName());
    if (!source.isFile() || !source.isReadable()) {
        complete(tr("Cannot read the source file."));
        return;
    }
    if (StemInfoImporter::hasStemFileExtension(source.fileName())) {
        complete(tr("Already a stem file."));
        return;
    }
    m_target = source.dir().filePath(source.completeBaseName() + ".stem.mp4");
    if (QFileInfo::exists(m_target)) {
        complete(tr("File already exists: %1").arg(m_target));
        return;
    }
    // Stage beside the source so an interrupted run leaves no partial target.
    m_output = std::make_unique<QTemporaryDir>(source.dir().filePath(".mixxx-stems-XXXXXX"));
    if (!m_output->isValid()) {
        complete(m_output->errorString());
        return;
    }
    m_log.clear();
    m_process.start(m_program, QStringList{"generate", source.absoluteFilePath(), m_output->path()} + m_options);
}

void StemGenerator::processFinished(int exitCode, QProcess::ExitStatus status) {
    if (m_canceled) {
        m_output.reset();
        next();
        return;
    }
    if (status != QProcess::NormalExit || exitCode != 0) {
        complete(tr("Stemgen failed (exit code %1). %2")
                        .arg(exitCode)
                        .arg(QString::fromLocal8Bit(m_log).trimmed()));
        return;
    }
    const auto results = QDir(m_output->path()).entryInfoList({"*.mp4", "*.m4a"}, QDir::Files | QDir::NoSymLinks);
    if (results.size() != 1 ||
            StemInfoImporter::importStemInfos(results.first().absoluteFilePath()).size() != 4) {
        complete(tr("Stemgen did not produce a valid four-stem file."));
        return;
    }
    QFile result(results.first().absoluteFilePath());
    if (!result.rename(m_target)) {
        complete(result.errorString());
        return;
    }
    complete(m_import(m_files.at(m_index), m_target) ? QString() : tr("Saved but could not import %1.").arg(m_target));
}

void StemGenerator::complete(const QString& error) {
    if (!error.isEmpty()) {
        m_errors.append(m_files.at(m_index) + ": " + error);
    }
    ++m_index;
    m_output.reset();
    QTimer::singleShot(0, this, &StemGenerator::next);
}

} // namespace mixxx
