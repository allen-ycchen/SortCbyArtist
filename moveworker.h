#ifndef MOVEWORKER_H
#define MOVEWORKER_H

#include <QHash>
#include <QObject>
#include <QString>
#include <QVector>

struct MoveJob
{
    int actionIndex = -1;
    QString sourcePath;
    QString destinationPath;
    QString categoryFolderPath;
    QString displayName;
    bool createCategoryFolder = false;
    bool createSingleFolder = false;
};

class MoveWorker : public QObject
{
    Q_OBJECT

public:
    explicit MoveWorker(QObject *parent = nullptr);

    void setJobs(const QVector<MoveJob> &jobs);

public slots:
    void process();

signals:
    void itemFinished(int actionIndex,
                      bool success,
                      const QString &status,
                      const QString &reason);
    void progress(int completed, int total, const QString &displayName);
    void finished();

private:
    static bool copyDirectoryTree(const QString &sourcePath,
                                  const QString &destinationPath,
                                  QString &error);
    static bool moveDirectory(const QString &sourcePath,
                              const QString &destinationPath,
                              QString &error);

    QVector<MoveJob> jobs_;
};

#endif // MOVEWORKER_H
