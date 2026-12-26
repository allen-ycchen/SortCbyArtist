#include "mainwindow.h"
#include "moveworker.h"

#include <QAbstractItemView>
#include <QDir>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QStringConverter>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextStream>
#include <QThread>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

namespace
{
QString pathForDisplay(const QString &path)
{
    return QDir::toNativeSeparators(path);
}

bool samePath(const QString &left, const QString &right)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(left)).compare(
               QDir::cleanPath(QDir::fromNativeSeparators(right)),
               Qt::CaseInsensitive) == 0;
}

bool isInsidePath(const QString &child, const QString &parent)
{
    const QString childPath = QDir::cleanPath(QDir::fromNativeSeparators(child));
    QString parentPath = QDir::cleanPath(QDir::fromNativeSeparators(parent));
    if (!parentPath.endsWith('/')) {
        parentPath += '/';
    }
    return childPath.startsWith(parentPath, Qt::CaseInsensitive);
}

const QStringList &specialContainerNames()
{
    static const QStringList names = {
        QStringLiteral("單檔"),
        QStringLiteral("單檔(netorare,special)"),
        QStringLiteral("單檔(futanari,corruption)"),
        QStringLiteral("CG like(netorare,special)"),
        QStringLiteral("CG like(futanari,corruption)")
    };
    return names;
}

bool isSpecialContainerName(const QString &name)
{
    const QString normalized = name.trimmed();
    for (const QString &specialName : specialContainerNames()) {
        if (normalized == specialName) {
            return true;
        }
    }
    return false;
}
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("漫畫整理工具"));
    resize(1200, 720);

    auto *centralWidget = new QWidget(this);
    auto *mainLayout = new QVBoxLayout(centralWidget);
    auto *pathLayout = new QFormLayout();

    auto *sourceRow = new QWidget(centralWidget);
    auto *sourceRowLayout = new QHBoxLayout(sourceRow);
    sourceRowLayout->setContentsMargins(0, 0, 0, 0);
    sourceEdit_ = new QLineEdit(sourceRow);
    sourceEdit_->setPlaceholderText(QStringLiteral("選擇要整理的來源資料夾"));
    auto *sourceBrowseButton = new QPushButton(QStringLiteral("瀏覽..."), sourceRow);
    sourceRowLayout->addWidget(sourceEdit_);
    sourceRowLayout->addWidget(sourceBrowseButton);

    auto *destinationRow = new QWidget(centralWidget);
    auto *destinationRowLayout = new QHBoxLayout(destinationRow);
    destinationRowLayout->setContentsMargins(0, 0, 0, 0);
    destinationEdit_ = new QLineEdit(destinationRow);
    destinationEdit_->setPlaceholderText(QStringLiteral("選擇整理後的目的地資料夾"));
    auto *destinationBrowseButton = new QPushButton(QStringLiteral("瀏覽..."), destinationRow);
    destinationRowLayout->addWidget(destinationEdit_);
    destinationRowLayout->addWidget(destinationBrowseButton);

    pathLayout->addRow(QStringLiteral("來源資料夾"), sourceRow);
    pathLayout->addRow(QStringLiteral("目的地資料夾"), destinationRow);
    mainLayout->addLayout(pathLayout);

    auto *buttonLayout = new QHBoxLayout();
    scanButton_ = new QPushButton(QStringLiteral("掃描並預覽"), centralWidget);
    executeButton_ = new QPushButton(QStringLiteral("確認搬移"), centralWidget);
    executeButton_->setEnabled(false);
    buttonLayout->addWidget(scanButton_);
    buttonLayout->addWidget(executeButton_);
    buttonLayout->addStretch();
    mainLayout->addLayout(buttonLayout);

    previewTable_ = new QTableWidget(centralWidget);
    previewTable_->setColumnCount(7);
    previewTable_->setHorizontalHeaderLabels({
        QStringLiteral("狀態"),
        QStringLiteral("來源資料夾"),
        QStringLiteral("分類"),
        QStringLiteral("社團"),
        QStringLiteral("作者"),
        QStringLiteral("目的地"),
        QStringLiteral("說明")
    });
    previewTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    previewTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    previewTable_->setAlternatingRowColors(true);
    previewTable_->horizontalHeader()->setStretchLastSection(true);
    previewTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    previewTable_->horizontalHeader()->resizeSection(0, 105);
    previewTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    previewTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    previewTable_->horizontalHeader()->resizeSection(2, 90);
    previewTable_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Interactive);
    previewTable_->horizontalHeader()->resizeSection(3, 150);
    previewTable_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Interactive);
    previewTable_->horizontalHeader()->resizeSection(4, 150);
    previewTable_->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Stretch);
    mainLayout->addWidget(previewTable_, 1);

    statusLabel_ = new QLabel(QStringLiteral("請選擇來源與目的地資料夾。"), centralWidget);
    mainLayout->addWidget(statusLabel_);

    logEdit_ = new QPlainTextEdit(centralWidget);
    logEdit_->setReadOnly(true);
    logEdit_->setMaximumBlockCount(500);
    logEdit_->setMaximumHeight(130);
    mainLayout->addWidget(logEdit_);

    setCentralWidget(centralWidget);

    connect(sourceBrowseButton, &QPushButton::clicked,
            this, &MainWindow::browseSourceDirectory);
    connect(destinationBrowseButton, &QPushButton::clicked,
            this, &MainWindow::browseDestinationDirectory);
    connect(scanButton_, &QPushButton::clicked,
            this, &MainWindow::scanDirectories);
    connect(executeButton_, &QPushButton::clicked,
            this, &MainWindow::executeMoves);
}

MainWindow::~MainWindow()
{
    if (scanWatcher_ != nullptr) {
        scanWatcher_->future().waitForFinished();
        scanWatcher_ = nullptr;
    }
    if (moveThread_ != nullptr) {
        moveThread_->quit();
        moveThread_->wait();
        moveThread_ = nullptr;
        moveWorker_ = nullptr;
    }
}

QString MainWindow::normalizeName(const QString &value)
{
    QString normalized = value.trimmed();
    normalized.replace(QChar(u'（'), QChar(u'('));
    normalized.replace(QChar(u'）'), QChar(u')'));
    normalized.replace(QChar(u'［'), QChar(u'['));
    normalized.replace(QChar(u'］'), QChar(u']'));
    return normalized;
}

QStringList MainWindow::splitAuthors(const QString &value)
{
    const QRegularExpression separator(QStringLiteral("[、,，&+＋×]"));
    const QStringList parts = value.split(separator, Qt::SkipEmptyParts);
    QStringList authors;
    for (const QString &part : parts) {
        const QString author = part.trimmed();
        if (!author.isEmpty()) {
            authors.append(author);
        }
    }
    return authors;
}

QString MainWindow::canonicalAuthorKey(const QStringList &authors)
{
    QStringList normalized;
    normalized.reserve(authors.size());
    for (const QString &author : authors) {
        normalized.append(normalizeName(author));
    }
    std::sort(normalized.begin(), normalized.end(), [](const QString &left, const QString &right) {
        return QString::compare(left, right, Qt::CaseSensitive) < 0;
    });
    return normalized.join(QChar(0x1f));
}

int MainWindow::matchingParenthesis(const QString &value, int openIndex)
{
    if (openIndex < 0 || openIndex >= value.size() || value.at(openIndex) != QChar(u'(')) {
        return -1;
    }

    int depth = 0;
    for (int index = openIndex; index < value.size(); ++index) {
        if (value.at(index) == QChar(u'(')) {
            ++depth;
        } else if (value.at(index) == QChar(u')')) {
            --depth;
            if (depth == 0) {
                return index;
            }
        }
    }
    return -1;
}

MainWindow::ParsedFolder MainWindow::parseSourceFolder(const QFileInfo &info)
{
    ParsedFolder result;
    result.sourcePath = info.absoluteFilePath();
    result.originalName = info.fileName();

    const QString name = normalizeName(info.fileName());
    int cursor = 0;
    while (cursor < name.size() && name.at(cursor).isSpace()) {
        ++cursor;
    }

    // Event prefixes such as (C77) are ignored for parsing only. The original
    // folder name remains unchanged and is used when the folder is moved.
    while (cursor < name.size() && name.at(cursor) == QChar(u'(')) {
        const int closeIndex = matchingParenthesis(name, cursor);
        if (closeIndex < 0) {
            result.reason = QStringLiteral("開頭括號沒有閉合");
            return result;
        }
        cursor = closeIndex + 1;
        while (cursor < name.size() && name.at(cursor).isSpace()) {
            ++cursor;
        }
    }

    if (cursor >= name.size() || name.at(cursor) != QChar(u'[')) {
        result.reason = QStringLiteral("名稱開頭不是 [，無法解析");
        return result;
    }

    const int closeBracket = name.indexOf(QChar(u']'), cursor + 1);
    if (closeBracket < 0) {
        result.reason = QStringLiteral("分類括號沒有閉合");
        return result;
    }

    const QString block = name.mid(cursor + 1, closeBracket - cursor - 1).trimmed();

    if (block.isEmpty()) {
        result.reason = QStringLiteral("分類括號內容為空");
        return result;
    }

    int depth = 0;
    int lastTopLevelOpen = -1;
    int lastTopLevelClose = -1;
    for (int index = 0; index < block.size(); ++index) {
        if (block.at(index) == QChar(u'(')) {
            if (depth == 0) {
                lastTopLevelOpen = index;
            }
            ++depth;
        } else if (block.at(index) == QChar(u')')) {
            --depth;
            if (depth < 0) {
                result.reason = QStringLiteral("分類括號格式錯誤");
                return result;
            }
            if (depth == 0) {
                lastTopLevelClose = index;
            }
        }
    }
    if (depth != 0) {
        result.reason = QStringLiteral("分類括號格式錯誤");
        return result;
    }

    QString authorBlock = block;
    if (lastTopLevelOpen >= 0
        && lastTopLevelClose == block.size() - 1
        && lastTopLevelOpen < lastTopLevelClose) {
        result.groupName = normalizeName(block.left(lastTopLevelOpen));
        authorBlock = block.mid(lastTopLevelOpen + 1,
                                lastTopLevelClose - lastTopLevelOpen - 1).trimmed();
        if (result.groupName.isEmpty()) {
            result.reason = QStringLiteral("社團名為空");
            return result;
        }
    }

    result.authors = splitAuthors(authorBlock);
    if (result.authors.isEmpty()) {
        result.reason = QStringLiteral("作者名為空");
        return result;
    }

    result.canonicalAuthors = canonicalAuthorKey(result.authors);
    if (result.authors.size() >= 2) {
        if (result.groupName.isEmpty()) {
            result.reason = QStringLiteral("複數作者但沒有社團名");
            return result;
        }
        result.category = Category::Group;
        result.categoryKey = result.groupName;
    } else {
        result.category = Category::Author;
        result.categoryKey = result.authors.first();
    }

    result.valid = true;
    return result;
}

MainWindow::DestinationFolder MainWindow::parseDestinationFolder(const QFileInfo &info)
{
    DestinationFolder result;
    result.path = info.absoluteFilePath();
    result.name = info.fileName();
    result.bareName = normalizeName(info.fileName());

    const QString name = normalizeName(info.fileName());
    int depth = 0;
    int lastTopLevelOpen = -1;
    int lastTopLevelClose = -1;
    for (int index = 0; index < name.size(); ++index) {
        if (name.at(index) == QChar(u'(')) {
            if (depth == 0) {
                lastTopLevelOpen = index;
            }
            ++depth;
        } else if (name.at(index) == QChar(u')')) {
            --depth;
            if (depth < 0) {
                return result;
            }
            if (depth == 0) {
                lastTopLevelClose = index;
            }
        }
    }

    if (depth == 0
        && lastTopLevelOpen >= 0
        && lastTopLevelClose == name.size() - 1
        && lastTopLevelOpen < lastTopLevelClose) {
        const QString group = normalizeName(name.left(lastTopLevelOpen));
        const QString authorBlock = name.mid(lastTopLevelOpen + 1,
                                             lastTopLevelClose - lastTopLevelOpen - 1).trimmed();
        const QStringList authors = splitAuthors(authorBlock);
        if (!group.isEmpty() && !authors.isEmpty()) {
            result.groupName = group;
            result.canonicalAuthors = canonicalAuthorKey(authors);
            result.hasGroupAndAuthors = true;
        }
    }
    return result;
}

QString MainWindow::categoryText(Category category)
{
    return category == Category::Author ? QStringLiteral("作者") : QStringLiteral("社團");
}

bool MainWindow::isValidFolderName(const QString &name, QString &reason)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed == QStringLiteral(".") || trimmed == QStringLiteral("..")) {
        reason = QStringLiteral("分類資料夾名稱為空或無效");
        return false;
    }
    if (trimmed.endsWith(QChar(u'.')) || trimmed.endsWith(QChar(u' '))) {
        reason = QStringLiteral("分類資料夾名稱不能以句點或空白結尾");
        return false;
    }
    if (trimmed.contains(QRegularExpression(QStringLiteral(R"([<>:"/\\|?*])")))) {
        reason = QStringLiteral("分類資料夾名稱包含 Windows 不允許的字元");
        return false;
    }
    return true;
}

int MainWindow::findDestination(const ParsedFolder &parsed,
                                const QVector<DestinationFolder> &destinations,
                                QString &reason) const
{
    auto choose = [&](const QString &description, const auto &predicate) {
        QVector<int> matches;
        for (int index = 0; index < destinations.size(); ++index) {
            if (predicate(destinations.at(index))) {
                matches.append(index);
            }
        }
        if (matches.size() == 1) {
            return matches.first();
        }
        if (matches.size() > 1) {
            reason = QStringLiteral("%1候選目的地不唯一").arg(description);
            return -2;
        }
        return -1;
    };

    const QString group = normalizeName(parsed.groupName);
    const QString author = normalizeName(parsed.authors.value(0));

    if (parsed.category == Category::Group) {
        int match = choose(QStringLiteral("社團與作者集合"), [&](const DestinationFolder &destination) {
            return destination.hasGroupAndAuthors
                   && normalizeName(destination.groupName) == group
                   && destination.canonicalAuthors == parsed.canonicalAuthors;
        });
        if (match != -1) {
            return match;
        }
        return choose(QStringLiteral("社團"), [&](const DestinationFolder &destination) {
            return normalizeName(destination.groupName) == group
                   || (!destination.hasGroupAndAuthors
                       && destination.bareName == group);
        });
    }

    if (!group.isEmpty()) {
        int match = choose(QStringLiteral("社團與作者"), [&](const DestinationFolder &destination) {
            return destination.hasGroupAndAuthors
                   && normalizeName(destination.groupName) == group
                   && destination.canonicalAuthors == parsed.canonicalAuthors;
        });
        if (match != -1) {
            return match;
        }
    }

    int match = choose(QStringLiteral("作者"), [&](const DestinationFolder &destination) {
        return (destination.hasGroupAndAuthors
                && destination.canonicalAuthors == parsed.canonicalAuthors)
               || (!destination.hasGroupAndAuthors && destination.bareName == author);
    });
    if (match != -1) {
        return match;
    }

    if (!group.isEmpty()) {
        match = choose(QStringLiteral("社團"), [&](const DestinationFolder &destination) {
            return normalizeName(destination.groupName) == group
                   || (!destination.hasGroupAndAuthors
                       && destination.bareName == group);
        });
    }
    return match;
}

bool MainWindow::writeReport(const QString &sourcePath,
                             const QString &destinationRoot,
                             const QVector<MoveAction> &actions,
                             QString &reportPath,
                             QString &error)
{
    const QString timestamp = QDateTime::currentDateTime().toString(
        QStringLiteral("yyyyMMdd_HHmmss"));
    const QString baseName = QStringLiteral("漫畫整理報告_%1").arg(timestamp);
    reportPath = QDir(sourcePath).filePath(baseName + QStringLiteral(".txt"));
    int suffix = 1;
    while (QFileInfo::exists(reportPath)) {
        reportPath = QDir(sourcePath).filePath(
            QStringLiteral("%1_%2.txt").arg(baseName).arg(suffix));
        ++suffix;
    }

    QFile report(reportPath);
    if (!report.open(QIODevice::WriteOnly | QIODevice::Text)) {
        error = QStringLiteral("無法建立報告檔：%1").arg(report.errorString());
        return false;
    }

    QTextStream stream(&report);
    stream.setEncoding(QStringConverter::Utf8);
    stream << QStringLiteral("漫畫整理報告\n");
    stream << QStringLiteral("產生時間：")
           << QDateTime::currentDateTime().toString(Qt::ISODate)
           << QLatin1Char('\n');
    stream << QStringLiteral("來源資料夾：") << sourcePath << QLatin1Char('\n');
    stream << QStringLiteral("目的地資料夾：") << destinationRoot << QLatin1Char('\n');
    stream << QLatin1Char('\n');
    stream << QStringLiteral("狀態\t來源資料夾\t分類\t社團\t作者\t目的地\t說明\n");

    for (const MoveAction &action : actions) {
        stream << action.status << QLatin1Char('\t')
               << action.parsed.originalName << QLatin1Char('\t')
               << (action.parsed.valid ? categoryText(action.parsed.category) : QString())
               << QLatin1Char('\t')
               << action.parsed.groupName << QLatin1Char('\t')
               << action.parsed.authors.join(QStringLiteral(", ")) << QLatin1Char('\t')
               << action.destinationPath << QLatin1Char('\t')
               << action.reason << QLatin1Char('\n');
    }
    report.close();
    return true;
}

void MainWindow::browseSourceDirectory()
{
    const QString path = QFileDialog::getExistingDirectory(
        this, QStringLiteral("選擇來源資料夾"), sourceEdit_->text());
    if (!path.isEmpty()) {
        sourceEdit_->setText(path);
    }
}

void MainWindow::browseDestinationDirectory()
{
    const QString path = QFileDialog::getExistingDirectory(
        this, QStringLiteral("選擇目的地資料夾"), destinationEdit_->text());
    if (!path.isEmpty()) {
        destinationEdit_->setText(path);
    }
}

void MainWindow::scanDirectories()
{
    if (scanWatcher_ != nullptr || moveThread_ != nullptr) {
        return;
    }

    actions_.clear();
    previewTable_->setUpdatesEnabled(false);
    previewTable_->setRowCount(0);
    previewTable_->setUpdatesEnabled(true);
    executeButton_->setEnabled(false);
    logEdit_->clear();

    const QString sourcePath = QDir::cleanPath(QDir(sourceEdit_->text().trimmed()).absolutePath());
    const QString destinationPath = QDir::cleanPath(
        QDir(destinationEdit_->text().trimmed()).absolutePath());
    const QFileInfo sourceInfo(sourcePath);
    const QFileInfo destinationInfo(destinationPath);

    if (sourceEdit_->text().trimmed().isEmpty()
        || destinationEdit_->text().trimmed().isEmpty()
        || !sourceInfo.isDir()
        || !destinationInfo.isDir()) {
        setMessage(QStringLiteral("來源與目的地都必須是存在的資料夾。"));
        return;
    }
    if (samePath(sourcePath, destinationPath)
        || isInsidePath(sourcePath, destinationPath)
        || isInsidePath(destinationPath, sourcePath)) {
        setMessage(QStringLiteral("來源與目的地不可相同，也不可互相包含。"));
        return;
    }

    scanButton_->setEnabled(false);
    sourceEdit_->setEnabled(false);
    destinationEdit_->setEnabled(false);
    setMessage(QStringLiteral("掃描中：正在建立分類計畫，請稍候。"));

    scanWatcher_ = new QFutureWatcher<ScanResult>(this);
    connect(scanWatcher_, &QFutureWatcher<ScanResult>::finished,
            this, &MainWindow::handleScanFinished);
    scanWatcher_->setFuture(QtConcurrent::run(
        [this, sourcePath, destinationPath]() {
            return buildScanPlan(sourcePath, destinationPath);
        }));
}

MainWindow::ScanResult MainWindow::buildScanPlan(const QString &sourcePath,
                                                 const QString &destinationPath) const
{
    // Keep the plan entirely local to the worker thread. The member vector is
    // only replaced after QFutureWatcher delivers the completed result.
    QVector<MoveAction> actions_;

    const QFileInfoList destinationEntries = QDir(destinationPath).entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot,
        QDir::Name | QDir::IgnoreCase);
    QVector<DestinationFolder> destinations;
    destinations.reserve(destinationEntries.size());
    for (const QFileInfo &entry : destinationEntries) {
        destinations.append(parseDestinationFolder(entry));
    }

    const QFileInfoList rootEntries = QDir(sourcePath).entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot,
        QDir::Name | QDir::IgnoreCase);
    const QString singleFolderPath = QDir(sourcePath).filePath(QStringLiteral("單檔"));
    QVector<QFileInfo> sourceEntries;
    sourceEntries.reserve(rootEntries.size());
    QHash<QString, bool> specialContainerRoots;
    for (const QFileInfo &entry : rootEntries) {
        if (!isSpecialContainerName(entry.fileName())) {
            sourceEntries.append(entry);
            continue;
        }

        const QString specialPath = QDir::cleanPath(entry.absoluteFilePath());
        specialContainerRoots.insert(specialPath, true);
        const QFileInfoList specialEntries = QDir(specialPath).entryInfoList(
            QDir::Dirs | QDir::NoDotAndDotDot,
            QDir::Name | QDir::IgnoreCase);
        for (const QFileInfo &specialEntry : specialEntries) {
            sourceEntries.append(specialEntry);
        }
    }

    QVector<ParsedFolder> parsedSources;
    parsedSources.reserve(sourceEntries.size());
    QHash<QString, bool> knownGroups;
    for (const DestinationFolder &destination : destinations) {
        if (destination.hasGroupAndAuthors) {
            knownGroups.insert(normalizeName(destination.groupName), true);
        }
    }
    for (const QFileInfo &entry : sourceEntries) {
        bool fromSpecialFolder = false;
        for (auto specialIt = specialContainerRoots.cbegin();
             specialIt != specialContainerRoots.cend();
             ++specialIt) {
            if (isInsidePath(entry.absoluteFilePath(), specialIt.key())) {
                fromSpecialFolder = true;
                break;
            }
        }
        ParsedFolder parsed = parseSourceFolder(entry);
        parsed.fromSpecialFolder = fromSpecialFolder;
        if (parsed.valid && !parsed.groupName.isEmpty()) {
            knownGroups.insert(normalizeName(parsed.groupName), true);
        }
        parsedSources.append(parsed);
    }

    QHash<QString, QHash<QString, bool>> groupAuthors;
    QHash<QString, QHash<QString, bool>> authorGroups;
    QHash<QString, bool> groupsWithMultipleAuthors;
    for (const ParsedFolder &parsed : parsedSources) {
        if (!parsed.valid || parsed.groupName.isEmpty()) {
            continue;
        }
        const QString group = normalizeName(parsed.groupName);
        if (parsed.authors.size() == 1) {
            const QString author = normalizeName(parsed.authors.first());
            groupAuthors[group].insert(author, true);
            authorGroups[author].insert(group, true);
        } else if (parsed.authors.size() >= 2) {
            groupsWithMultipleAuthors.insert(group, true);
        }
    }

    QHash<QString, QString> oneToOneCategoryNames;
    for (auto groupIt = groupAuthors.cbegin(); groupIt != groupAuthors.cend(); ++groupIt) {
        if (groupIt.value().size() != 1 || groupsWithMultipleAuthors.contains(groupIt.key())) {
            continue;
        }
        const QString author = groupIt.value().constBegin().key();
        if (authorGroups.value(author).size() == 1) {
            oneToOneCategoryNames.insert(
                groupIt.key(),
                QStringLiteral("%1 (%2)").arg(groupIt.key(), author));
        }
    }

    // A unique group/author relationship uses the complete name as the new
    // classification folder, e.g. "ELHEART'S (息吹ポン)".
    for (ParsedFolder &parsed : parsedSources) {
        if (!parsed.valid
            || parsed.category != Category::Author
            || parsed.groupName.isEmpty()
            || parsed.authors.size() != 1) {
            continue;
        }
        const QString combinedName = oneToOneCategoryNames.value(
            normalizeName(parsed.groupName));
        if (!combinedName.isEmpty()) {
            parsed.categoryKey = combinedName;
        }
    }

    // A bare [name] is normally an author. If the same name is also proven
    // to be a group by a collaboration entry, treat the bare entry as a
    // group-only release so it joins that group's folder.
    for (ParsedFolder &parsed : parsedSources) {
        if (parsed.valid
            && parsed.category == Category::Author
            && parsed.groupName.isEmpty()
            && knownGroups.contains(normalizeName(parsed.categoryKey))) {
            parsed.category = Category::Group;
            parsed.groupName = parsed.categoryKey;
            parsed.categoryKey = parsed.groupName;
            parsed.authors.clear();
            parsed.canonicalAuthors.clear();
        }
    }

    QHash<QString, int> unmatchedCounts;
    QVector<int> unmatchedIndexes;

    for (const ParsedFolder &parsed : parsedSources) {
        MoveAction action;
        action.parsed = parsed;
        if (!action.parsed.valid) {
            action.status = QStringLiteral("跳過");
            action.reason = action.parsed.reason;
            actions_.append(action);
            continue;
        }

        QString matchReason;
        const int destinationIndex = findDestination(
            action.parsed, destinations, matchReason);
        if (destinationIndex == -2) {
            action.status = QStringLiteral("跳過");
            action.reason = matchReason;
            actions_.append(action);
            continue;
        }
        if (destinationIndex >= 0) {
            action.categoryFolderPath = destinations.at(destinationIndex).path;
            action.destinationPath = QDir(action.categoryFolderPath).filePath(
                action.parsed.originalName);
            action.status = QFileInfo::exists(action.destinationPath)
                                ? QStringLiteral("衝突")
                                : QStringLiteral("待搬移");
            action.reason = QFileInfo::exists(action.destinationPath)
                                ? QStringLiteral("目的地已有同名資料夾")
                                : QStringLiteral("命中既有分類資料夾");
            action.canMove = !QFileInfo::exists(action.destinationPath);
            actions_.append(action);
            continue;
        }

        const QString countKey = QStringLiteral("%1\x1f%2")
                                     .arg(action.parsed.category == Category::Author ? 'A' : 'G')
                                     .arg(normalizeName(action.parsed.categoryKey));
        unmatchedCounts[countKey] = unmatchedCounts.value(countKey) + 1;
        unmatchedIndexes.append(actions_.size());
        action.status = QStringLiteral("待判定");
        action.reason = QStringLiteral("沒有既有目的地");
        actions_.append(action);
    }

    for (const int index : unmatchedIndexes) {
        MoveAction &action = actions_[index];
        const QString countKey = QStringLiteral("%1\x1f%2")
                                     .arg(action.parsed.category == Category::Author ? 'A' : 'G')
                                     .arg(normalizeName(action.parsed.categoryKey));
        const int count = unmatchedCounts.value(countKey);
        if (count < 2) {
            if (action.parsed.fromSpecialFolder) {
                action.status = QStringLiteral("保留於特殊資料夾");
                action.reason = QStringLiteral("未命中且同分類只有 %1 筆，已位於特殊資料夾")
                                    .arg(count);
            } else {
                action.categoryFolderPath = singleFolderPath;
                action.destinationPath = QDir(singleFolderPath).filePath(
                    action.parsed.originalName);
                action.createSingleFolder = true;
                if (QFileInfo::exists(action.destinationPath)) {
                    action.status = QStringLiteral("衝突");
                    action.reason = QStringLiteral("單檔資料夾已有同名資料夾");
                } else {
                    action.status = QStringLiteral("待移至單檔");
                    action.reason = QStringLiteral("未命中且同分類只有 %1 筆")
                                        .arg(count);
                    action.canMove = true;
                }
            }
            continue;
        }

        QString folderReason;
        if (!isValidFolderName(action.parsed.categoryKey, folderReason)) {
            action.status = QStringLiteral("跳過");
            action.reason = folderReason;
            continue;
        }

        action.categoryFolderPath = QDir(destinationPath).filePath(action.parsed.categoryKey);
        action.destinationPath = QDir(action.categoryFolderPath).filePath(
            action.parsed.originalName);
        action.createCategoryFolder = true;
        if (QFileInfo::exists(action.categoryFolderPath)
            && !QFileInfo(action.categoryFolderPath).isDir()) {
            action.status = QStringLiteral("衝突");
            action.reason = QStringLiteral("分類名稱對應到既有檔案");
            continue;
        }
        if (QFileInfo::exists(action.destinationPath)) {
            action.status = QStringLiteral("衝突");
            action.reason = QStringLiteral("目的地已有同名資料夾");
            continue;
        }
        action.status = QStringLiteral("待建立並搬移");
        action.reason = QStringLiteral("同分類有 %1 筆來源資料夾").arg(count);
        action.canMove = true;
    }

    ScanResult result;
    result.actions = std::move(actions_);
    result.sourcePath = sourcePath;
    result.destinationPath = destinationPath;
    return result;
}

void MainWindow::handleScanFinished()
{
    if (scanWatcher_ == nullptr) {
        return;
    }

    const ScanResult result = scanWatcher_->result();
    scanWatcher_->deleteLater();
    scanWatcher_ = nullptr;
    actions_ = result.actions;

    populatePreview();
    int movableCount = 0;
    for (const MoveAction &action : actions_) {
        if (action.canMove) {
            ++movableCount;
        }
    }
    executeButton_->setEnabled(movableCount > 0);
    scanButton_->setEnabled(true);
    sourceEdit_->setEnabled(true);
    destinationEdit_->setEnabled(true);
    setMessage(QStringLiteral("掃描完成：%1 個來源資料夾，%2 個可搬移。")
                   .arg(actions_.size())
                   .arg(movableCount));
    appendLog(QStringLiteral("來源：%1").arg(pathForDisplay(result.sourcePath)));
    appendLog(QStringLiteral("目的地：%1").arg(pathForDisplay(result.destinationPath)));
}

void MainWindow::executeMoves()
{
    if (moveThread_ != nullptr) {
        return;
    }

    int movableCount = 0;
    for (const MoveAction &action : actions_) {
        if (action.canMove) {
            ++movableCount;
        }
    }
    if (movableCount == 0) {
        setMessage(QStringLiteral("沒有可執行的搬移項目。"));
        return;
    }

    const auto answer = QMessageBox::question(
        this,
        QStringLiteral("確認搬移"),
        QStringLiteral("即將搬移 %1 個資料夾，是否繼續？\n\n不會覆蓋既有資料夾。")
            .arg(movableCount),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (answer != QMessageBox::Yes) {
        return;
    }

    QVector<MoveJob> jobs;
    jobs.reserve(movableCount);
    for (int actionIndex = 0; actionIndex < actions_.size(); ++actionIndex) {
        MoveAction &action = actions_[actionIndex];
        if (!action.canMove) {
            continue;
        }

        MoveJob job;
        job.actionIndex = actionIndex;
        job.sourcePath = action.parsed.sourcePath;
        job.destinationPath = action.destinationPath;
        job.categoryFolderPath = action.categoryFolderPath;
        job.displayName = action.parsed.originalName;
        job.createCategoryFolder = action.createCategoryFolder;
        job.createSingleFolder = action.createSingleFolder;
        jobs.append(job);

        action.status = QStringLiteral("搬移中");
        action.reason = QStringLiteral("背景搬移中");
        action.canMove = false;
    }

    pendingMoveCount_ = jobs.size();
    movedCount_ = 0;
    failedCount_ = 0;
    populatePreview();
    executeButton_->setEnabled(false);
    scanButton_->setEnabled(false);
    sourceEdit_->setEnabled(false);
    destinationEdit_->setEnabled(false);
    setMessage(QStringLiteral("搬移中：共 %1 個資料夾。處理工作在背景執行。")
                   .arg(jobs.size()));

    moveThread_ = new QThread(this);
    moveWorker_ = new MoveWorker();
    moveWorker_->setJobs(jobs);
    moveWorker_->moveToThread(moveThread_);

    connect(moveThread_, &QThread::started,
            moveWorker_, &MoveWorker::process);
    connect(moveWorker_, &MoveWorker::itemFinished,
            this, &MainWindow::handleMoveItemFinished);
    connect(moveWorker_, &MoveWorker::progress,
            this, &MainWindow::handleMoveProgress);
    connect(moveWorker_, &MoveWorker::finished,
            this, &MainWindow::handleMoveFinished);
    connect(moveWorker_, &MoveWorker::finished,
            moveThread_, &QThread::quit);
    connect(moveThread_, &QThread::finished,
            this, &MainWindow::handleMoveThreadFinished);
    connect(moveThread_, &QThread::finished,
            moveWorker_, &QObject::deleteLater);
    connect(moveThread_, &QThread::finished,
            moveThread_, &QObject::deleteLater);
    moveThread_->start();
}

void MainWindow::handleMoveItemFinished(int actionIndex,
                                        bool success,
                                        const QString &status,
                                        const QString &reason)
{
    if (actionIndex < 0 || actionIndex >= actions_.size()) {
        return;
    }

    MoveAction &action = actions_[actionIndex];
    action.status = status;
    action.reason = reason;
    action.canMove = false;
    if (success) {
        ++movedCount_;
    } else {
        ++failedCount_;
    }
    if (pendingMoveCount_ > 0) {
        --pendingMoveCount_;
    }
    populatePreviewRow(actionIndex);
}

void MainWindow::handleMoveProgress(int completed,
                                    int total,
                                    const QString &displayName)
{
    setMessage(QStringLiteral("搬移中：%1/%2 - %3")
                   .arg(completed)
                   .arg(total)
                   .arg(displayName));
}

void MainWindow::handleMoveFinished()
{
    const QString sourcePath = QDir::cleanPath(
        QDir(sourceEdit_->text().trimmed()).absolutePath());
    const QString destinationRoot = QDir::cleanPath(
        QDir(destinationEdit_->text().trimmed()).absolutePath());
    QString reportPath;
    QString reportError;
    const bool reportWritten = writeReport(
        sourcePath, destinationRoot, actions_, reportPath, reportError);

    QString summary = QStringLiteral("搬移完成：成功 %1，失敗或衝突 %2。")
                          .arg(movedCount_)
                          .arg(failedCount_);
    if (reportWritten) {
        summary += QStringLiteral(" 報告已產出。");
        appendLog(QStringLiteral("報告：%1").arg(pathForDisplay(reportPath)));
    } else {
        summary += QStringLiteral(" 報告產出失敗。");
        appendLog(QStringLiteral("報告失敗：%1").arg(reportError));
    }
    setMessage(summary);
    appendLog(QStringLiteral("成功搬移 %1 個資料夾。失敗或衝突 %2 個。")
                  .arg(movedCount_)
                  .arg(failedCount_));
}

void MainWindow::handleMoveThreadFinished()
{
    moveThread_ = nullptr;
    moveWorker_ = nullptr;
    scanButton_->setEnabled(true);
    sourceEdit_->setEnabled(true);
    destinationEdit_->setEnabled(true);
}

void MainWindow::setMessage(const QString &message)
{
    statusLabel_->setText(message);
}

void MainWindow::appendLog(const QString &message)
{
    logEdit_->appendPlainText(message);
}

void MainWindow::populatePreview()
{
    previewTable_->setUpdatesEnabled(false);
    previewTable_->setRowCount(actions_.size());
    for (int row = 0; row < actions_.size(); ++row) {
        populatePreviewRow(row);
    }
    previewTable_->setUpdatesEnabled(true);
    previewTable_->viewport()->update();
}

void MainWindow::populatePreviewRow(int row)
{
    if (row < 0 || row >= actions_.size()) {
        return;
    }

    const MoveAction &action = actions_.at(row);
    const QString authors = action.parsed.authors.join(QStringLiteral(", "));
    const QStringList values = {
        action.status,
        action.parsed.originalName,
        action.parsed.valid ? categoryText(action.parsed.category) : QString(),
        action.parsed.groupName,
        authors,
        action.destinationPath,
        action.reason
    };
    for (int column = 0; column < values.size(); ++column) {
        auto *item = new QTableWidgetItem(values.at(column));
        if (column == 1 || column == 5) {
            item->setToolTip(values.at(column));
        }
        previewTable_->setItem(row, column, item);
    }
}
