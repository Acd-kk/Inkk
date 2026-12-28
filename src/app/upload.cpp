#include "mainwindow.h"
#include "integrations/imagehost.h"
#include "editor/markdowneditor.h"
#include "integrations/vault.h"
#include "ui/dialog.h"
#include "ui/formcontrols.h"

#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QUuid>

namespace inkk {

bool MainWindow::configureHost()
{
    const auto saved = ImageHost::load();
    Dialog box(this,tr("图片托管"));
    box.setMinimumWidth(530);
    auto *form = new QFormLayout(box.body());
    form->setContentsMargins(0,0,0,0);
    form->setVerticalSpacing(11);
    form->setHorizontalSpacing(20);
    form->setLabelAlignment(Qt::AlignLeft|Qt::AlignVCenter);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto *vendor = new ChoiceField;
    vendor->addItems({tr("S3 兼容存储"),"Cloudflare R2",tr("阿里云 OSS")});
    vendor->setCurrentIndex(int(saved.vendor));
    form->addRow(tr("图床"),vendor);
    auto field = [&](QString label,QString value,QString hint = {}) {
        auto *edit = new QLineEdit(value);
        edit->setPlaceholderText(hint);
        form->addRow(label,edit);
        return edit;
    };
    auto *endpoint = field(tr("服务地址"),saved.endpoint);
    auto *bucket = field(tr("存储桶"),saved.bucket,"my-bucket");
    auto *region = field(tr("区域"),saved.region);
    auto *prefix = field(tr("目录前缀"),saved.prefix,"inkk");
    auto *domain = field(tr("访问地址"),saved.publicRoot,"https://images.example.org");
    auto *key = field("Access Key ID",saved.key);
    auto *secret = field("Secret Access Key",saved.secret);
    secret->setEchoMode(QLineEdit::Password);
    secret->setClearButtonEnabled(true);
    for (auto *edit : {endpoint,bucket,key}) connect(edit,&QLineEdit::textChanged,secret,&QLineEdit::clear);
    auto *virtualHost = new QCheckBox(tr("将桶名称放在主机名前（虚拟主机式）"));
    virtualHost->setChecked(saved.virtualHost);
    form->addRow(virtualHost);
    auto *persist = new QCheckBox(tr("将密钥保存在 Windows 凭据管理器"));
    persist->setChecked(vault::persistent() && settings.value("uploads/remember",false).toBool());
    persist->setVisible(vault::persistent());
    form->addRow(persist);
    auto update = [&] {
        const int which=vendor->currentIndex();
        virtualHost->setVisible(which==0);
        region->setEnabled(which!=1);
        if (which==1) region->setText("auto");
        region->setPlaceholderText(which==2?"cn-hangzhou":"us-east-1");
        endpoint->setPlaceholderText(which==2?"https://oss-cn-hangzhou.aliyuncs.com":
                                      which==1?"https://ACCOUNT.r2.cloudflarestorage.com":
                                               "https://s3.us-east-1.amazonaws.com");
    };
    update();
    connect(vendor,&QComboBox::currentIndexChanged,&box,[&]{
        endpoint->clear();
        bucket->clear();
        region->clear();
        key->clear();
        secret->clear();
        domain->clear();
        update();
    });
    auto *note = new QLabel(tr("仅「上传图片并插入链接」会发送图片。粘贴和拖入仍在本地处理。访问地址填写已经指向存储桶的 HTTPS 网址，Inkk 不会更改公开权限。"));
    note->setWordWrap(true);
    note->setObjectName("status");
    form->addRow(note);
    auto clearError=[&box] { box.setError({}); };
    for (auto *edit : {endpoint,bucket,region,prefix,domain,key,secret})
        connect(edit,&QLineEdit::textChanged,&box,clearError);
    connect(vendor,&QComboBox::currentIndexChanged,&box,clearError);
    for (auto *check : {persist,virtualHost})
        connect(check,&QCheckBox::toggled,&box,clearError);
    auto *clear = box.addButton(Dialog::Discard,tr("清空配置"));
    clear->setVisible(!saved.key.isEmpty() || !saved.endpoint.isEmpty());
    box.addButton(Dialog::Cancel);
    auto *apply = box.addButton(Dialog::Primary,tr("保存"));
    connect(apply,&QPushButton::clicked,&box,[&]{
        ImageHost c{StorageVendor(vendor->currentIndex()),endpoint->text().trimmed(),
            bucket->text().trimmed(),region->text().trimmed(),key->text().trimmed(),secret->text().trimmed(),
            prefix->text().trimmed(),domain->text().trimmed(),virtualHost->isChecked()};
        const auto error = c.validate();
        if (!error.isEmpty()) {box.setError(error);return;}
        if (!vault::write("uploads",c.account(),c.secret,persist->isChecked())) {
            box.setError(tr("无法在凭据管理器中保存密钥。"));
            return;
        }
        if (!saved.key.isEmpty() && saved.account()!=c.account()) vault::write("uploads",saved.account(),{},false);
        settings.setValue("uploads/vendor",int(c.vendor));
        settings.setValue("uploads/endpoint",c.endpoint);
        settings.setValue("uploads/bucket",c.bucket);
        settings.setValue("uploads/region",c.region);
        settings.setValue("uploads/key",c.key);
        settings.setValue("uploads/prefix",c.prefix);
        settings.setValue("uploads/public",c.publicRoot);
        settings.setValue("uploads/virtual",c.virtualHost);
        settings.setValue("uploads/remember",persist->isChecked());
        box.accept();
    });
    connect(clear,&QPushButton::clicked,&box,[&] {
        if (!Dialog::confirm(&box,tr("清空图床配置？"),
                tr("将移除本机保存的图床设置和密钥，已上传的图片不受影响。"),tr("清空"))) return;
        if (!saved.key.isEmpty() && !vault::write("uploads",saved.account(),{},false)) {
            box.setError(tr("请检查 Windows 凭据管理器。"));
            return;
        }
        settings.remove("uploads");
        box.reject();
    });
    return box.exec()==QDialog::Accepted;
}

void MainWindow::uploadImage()
{
    auto config = ImageHost::load();
    if (!config.validate().isEmpty()) {
        if (!configureHost()) return;
        config = ImageHost::load();
    }
    const auto path = QFileDialog::getOpenFileName(this,tr("选择将上传到 %1 的图片").arg(config.bucket),
        active->directory(),tr("图片 (*.png *.jpg *.jpeg *.gif *.webp)"));
    if (path.isEmpty()) return;
    QFile file(path);
    auto type = QImageReader::imageFormat(path).toLower();
    if (type=="jpg") type="jpeg";
    if (!QList<QByteArray>{"png","jpeg","gif","webp"}.contains(type) || file.size()>32*1024*1024 ||
        !file.open(QIODevice::ReadOnly)) {
        Dialog::message(this,tr("无法上传"),tr("请选择不超过 32 MB 的 PNG、JPEG、GIF 或 WebP 图片。"));
        return;
    }
    const auto bytes = file.readAll();
    if (bytes.size()!=file.size() || file.error()!=QFile::NoError) {
        Dialog::message(this,tr("读取失败"),file.errorString());
        return;
    }
    const auto name = QUuid::createUuid().toString(QUuid::WithoutBraces)+"."+QString::fromLatin1(type);
    const auto upload = prepareUpload(config,bytes,"image/"+type,name,QDateTime::currentDateTimeUtc());
    if (!upload.error.isEmpty()) {Dialog::message(this,tr("上传失败"),upload.error);return;}
    QNetworkAccessManager manager;
    auto *job=manager.put(upload.request,bytes);
    Dialog progress(this,tr("正在上传图片"),Dialog::Prompt);
    progress.addText(tr("上传到 %1").arg(config.bucket));
    auto *bar=progress.addProgress(true);
    progress.addButton(Dialog::Cancel);
    connect(job,&QNetworkReply::uploadProgress,bar,[bar](qint64 done,qint64 total){
        if (total>0) bar->setValue(qMin(99,int(100*done/total)));
    });
    connect(job,&QNetworkReply::finished,&progress,&QDialog::accept);
    if (!job->isFinished() && progress.exec()!=QDialog::Accepted) {job->abort();return;}
    const auto status = job->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (job->error()!=QNetworkReply::NoError || status<200 || status>=300) {
        Dialog::message(this,tr("上传失败"),tr("请检查网络、区域、存储桶和凭据。HTTP %1").arg(status));
        return;
    }
    // Cache only bytes deliberately uploaded from this device. Markdown never
    // triggers a network request when opening somebody else's file.
    const auto local = uploadCachePath(upload.address);
    if (!local.isEmpty() && QDir().mkpath(QFileInfo(local).absolutePath())) {
        QSaveFile cache(local);
        if (cache.open(QIODevice::WriteOnly) && cache.write(bytes)==bytes.size()) cache.commit();
    }
    if (view==Preview) switchView(Edit);
    auto alt = QFileInfo(path).completeBaseName().replace("]",")").replace("[","(");
    editor->insertPlainText("!["+alt+"]("+upload.address+")");
    notify(tr("图片已上传"));
}
} // namespace inkk
