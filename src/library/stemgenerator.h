#pragma once

#include <QProcess>
#include <QTemporaryDir>
#include <functional>
#include <memory>

namespace mixxx {

// Run one Demucs process at a time to bound memory and GPU usage.
class StemGenerator final : public QObject {
    Q_OBJECT
  public:
    enum class Quality { Fast,
        High,
        Best };
    using Import = std::function<bool(const QString&, const QString&)>;

    static QString findProgram(bool cuda);
    StemGenerator(QObject* parent, QString program, Import importTrack);
    void start(QStringList files, Quality quality, bool cuda);
    void cancel();

  signals:
    void progress(int index, const QString& file);
    void finished(int imported, const QStringList& errors);

  private:
    void next();
    void complete(const QString& error);
    void processFinished(int exitCode, QProcess::ExitStatus status);

    const QString m_program;
    const Import m_import;
    QStringList m_files;
    QStringList m_options;
    QStringList m_errors;
    int m_index = 0;
    bool m_canceled = false;
    QString m_target;
    QByteArray m_log;
    std::unique_ptr<QTemporaryDir> m_output;
    QProcess m_process;
};
} // namespace mixxx
