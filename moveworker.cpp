#include "moveworker.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

MoveWorker::MoveWorker(QObject *parent)
    : QObject(parent)
{
}

void MoveWorker::setJobs(const QVector<MoveJob> &jobs)
{
    jobs_ = jobs;
}

bool MoveWorker::copyDirectoryTree(const QString &sourcePath,
                                   const QString &destinationPath,
                                   QString &error)
{
    if (!QDir().mkpath(destinationPath)) {
        error = QStringLiteral("無法建立暫存目的地");
        return false;
    }

    const QDir source(sourcePath);
    const QFileInfoList entries = source.entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot,
        QDir::DirsFirst | QDir::Name);
    for (const QFileInfo &entry : entries) {
        if (entry.isSymLink()) {
            error = QStringLiteral("資料夾包含連結項目，為避免循環而跳過：%1")
                        .arg(entry.fileName());
            return false;
        }

        const QString target = QDir(destinationPath).filePath(entry.fileName());
        if (entry.isDir()) {
            if (!copyDirectoryTree(entry.absoluteFilePath(), target, error)) {
                return false;
            }
            continue;
        }

        if (!QFile::copy(entry.absoluteFilePath(), target)) {
            error = QStringLiteral("無法複製檔案：%1").arg(entry.fileName());
            return false;
        }
        if (QFileInfo(target).size() != entry.size()) {
            error = QStringLiteral("複製後檔案大小驗證失敗：%1")
                        .arg(entry.fileName());
            return false;
        }
    }
    return true;
}

bool MoveWorker::moveDirectory(const QString &sourcePath,
                               const QString &destinationPath,
                               QString &error)
{
    if (QFileInfo::exists(destinationPath)) {
        error = QStringLiteral("目的地已存在同名資料夾");
        return false;
    }

    const QString destinationParent = QFileInfo(destinationPath).absolutePath();
    if (!QDir().mkpath(destinationParent)) {
        error = QStringLiteral("無法建立目的地資料夾");
        return false;
    }

    if (QDir().rename(sourcePath, destinationPath)) {
        return true;
    }

    // Cross-volume moves need copy, verification, and then source removal.
    if (!copyDirectoryTree(sourcePath, destinationPath, error)) {
        QDir(destinationPath).removeRecursively();
        return false;
    }
    if (!QDir(sourcePath).removeRecursively()) {
        error = QStringLiteral("已複製至目的地，但刪除來源資料夾失敗");
        return false;
    }
    return true;
}

void MoveWorker::process()
{
    QHash<QString, bool> createdFolders;
    const int total = jobs_.size();

    for (int index = 0; index < total; ++index) {
        const MoveJob &job = jobs_.at(index);
        bool success = false;
        QString status = QStringLiteral("失敗");
        QString reason;

        if (QFileInfo::exists(job.destinationPath)) {
            status = QStringLiteral("衝突");
            reason = QStringLiteral("執行前發現目的地已有同名資料夾");
        } else {
            const bool needsFolder = job.createCategoryFolder || job.createSingleFolder;
            const QString folderToCreate = job.createCategoryFolder
                                               ? job.categoryFolderPath
                                               : QFileInfo(job.destinationPath).absolutePath();
            if (needsFolder && !createdFolders.contains(folderToCreate)) {
                if (!QDir().mkpath(folderToCreate)) {
                    reason = job.createSingleFolder
                                 ? QStringLiteral("無法建立單檔資料夾")
                                 : QStringLiteral("無法建立分類資料夾");
                } else {
                    createdFolders.insert(folderToCreate, true);
                }
            }

            if (reason.isEmpty()) {
                success = moveDirectory(job.sourcePath, job.destinationPath, reason);
                if (success) {
                    status = QStringLiteral("已搬移");
                    reason = QStringLiteral("完成");
                }
            }
        }

        if (!success && reason.isEmpty()) {
            reason = QStringLiteral("未知搬移錯誤");
        }
        emit itemFinished(job.actionIndex, success, status, reason);
        emit progress(index + 1, total, job.displayName);
    }

    emit finished();
}
