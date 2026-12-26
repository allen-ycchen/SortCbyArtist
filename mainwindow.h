#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QMainWindow>
#include <QStringList>
#include <QVector>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QThread;
class MoveWorker;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private slots:
    void browseSourceDirectory();
    void browseDestinationDirectory();
    void scanDirectories();
    void executeMoves();
    void handleMoveItemFinished(int actionIndex,
                                bool success,
                                const QString &status,
                                const QString &reason);
    void handleMoveProgress(int completed,
                            int total,
                            const QString &displayName);
    void handleMoveFinished();
    void handleMoveThreadFinished();
    void handleScanFinished();

private:
    enum class Category
    {
        Author,
        Group
    };

    struct ParsedFolder
    {
        QString sourcePath;
        QString originalName;
        QString groupName;
        QStringList authors;
        QString canonicalAuthors;
        Category category = Category::Author;
        QString categoryKey;
        QString reason;
        bool valid = false;
        bool fromSpecialFolder = false;
    };

    struct DestinationFolder
    {
        QString path;
        QString name;
        QString bareName;
        QString groupName;
        QString canonicalAuthors;
        bool hasGroupAndAuthors = false;
    };

    struct MoveAction
    {
        ParsedFolder parsed;
        QString categoryFolderPath;
        QString destinationPath;
        QString status;
        QString reason;
        bool createCategoryFolder = false;
        bool createSingleFolder = false;
        bool canMove = false;
    };

    struct ScanResult
    {
        QVector<MoveAction> actions;
        QString sourcePath;
        QString destinationPath;
    };

    static QString normalizeName(const QString &value);
    static QStringList splitAuthors(const QString &value);
    static QString canonicalAuthorKey(const QStringList &authors);
    static int matchingParenthesis(const QString &value, int openIndex);
    static ParsedFolder parseSourceFolder(const QFileInfo &info);
    static DestinationFolder parseDestinationFolder(const QFileInfo &info);
    static QString categoryText(Category category);
    static bool isValidFolderName(const QString &name, QString &reason);
    static bool writeReport(const QString &sourcePath,
                            const QString &destinationRoot,
                            const QVector<MoveAction> &actions,
                            QString &reportPath,
                            QString &error);

    ScanResult buildScanPlan(const QString &sourcePath,
                             const QString &destinationPath) const;
    int findDestination(const ParsedFolder &parsed,
                        const QVector<DestinationFolder> &destinations,
                        QString &reason) const;
    void setMessage(const QString &message);
    void populatePreview();
    void populatePreviewRow(int row);
    void appendLog(const QString &message);

    QLineEdit *sourceEdit_ = nullptr;
    QLineEdit *destinationEdit_ = nullptr;
    QPushButton *scanButton_ = nullptr;
    QPushButton *executeButton_ = nullptr;
    QTableWidget *previewTable_ = nullptr;
    QPlainTextEdit *logEdit_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QVector<MoveAction> actions_;
    QFutureWatcher<ScanResult> *scanWatcher_ = nullptr;
    QThread *moveThread_ = nullptr;
    MoveWorker *moveWorker_ = nullptr;
    int pendingMoveCount_ = 0;
    int movedCount_ = 0;
    int failedCount_ = 0;
};

#endif // MAINWINDOW_H
