#include "LiquidDialog.h"
#include "CommandCodeEndpoint.h"
#include <QApplication>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <memory>

namespace {
const QString official=QStringLiteral("https://api.commandcode.ai/provider/v1");
const QString chat="openai-completions",responses="openai-responses",messages="anthropic-messages";
const QString endpointPolicy = QStringLiteral("请输入有效的 API 地址：仅允许 https://；本机回环地址（127.0.0.1、localhost、[::1]）可使用 http://。");
QString normalizedBase(const QString &input) {
    QUrl url(input.trimmed(),QUrl::StrictMode);
    if(!url.isValid()||url.host().isEmpty()||!url.userInfo().isEmpty()||url.hasQuery()||url.hasFragment()
       ||(url.scheme()!="http"&&url.scheme()!="https"))return {};
    QString path=url.path();
    while(path.endsWith('/'))path.chop(1);
    for(const QString &suffix:{QString("/chat/completions"),QString("/responses"),QString("/messages"),QString("/models")})
        if(path.endsWith(suffix)){path.chop(suffix.size());break;}
    url.setPath(path);
    if((url.scheme()=="https"&&url.port()==443)||(url.scheme()=="http"&&url.port()==80))url.setPort(-1);
    const QString host=url.host().toLower();
    if(url.scheme()=="http"&&host!="127.0.0.1"&&host!="localhost"&&host!="::1")return {};
    return url.toString(QUrl::FullyEncoded|QUrl::NormalizePathSegments);
}
QString providerId(const QString &base) {
    return "lqui-"+QString::fromLatin1(QCryptographicHash::hash(base.toUtf8(),QCryptographicHash::Sha256).toHex().left(16));
}
bool validModel(const QString &id) {
    static const QRegularExpression invalid("[\\s\\x00-\\x1f\\x7f]");
    return !id.isEmpty()&&id.size()<=256&&!id.contains(invalid)&&id!="__proto__"&&id!="constructor"&&id!="prototype";
}
bool readObject(const QString &path,QJsonObject &result) {
    QFile f(path);
    if(!f.exists()){result={};return true;}
    if(!f.open(QIODevice::ReadOnly))return false;
    QJsonParseError error;
    const auto doc=QJsonDocument::fromJson(f.readAll(),&error);
    if(error.error!=QJsonParseError::NoError||!doc.isObject())return false;
    result=doc.object();return true;
}
bool writeObject(const QString &path,const QJsonObject &value) {
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)||!file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner))return false;
    const auto bytes=QJsonDocument(value).toJson();
    return file.write(bytes)==bytes.size()&&file.commit();
}
QString storedKey(const QJsonObject &auth,const QString &base) {
    const auto credential=auth.value(providerId(base)).toObject();
    if(credential.value("type")=="api")return credential.value("key").toString();
    return {};
}
QString availableKey(const QJsonObject &auth,const QString &base,const QString &typed) {
    if(!typed.isEmpty())return typed;
    const auto saved=storedKey(auth,base);
    if(!saved.isEmpty())return saved;
    // The CLI account token is only valid for the exact first-party endpoint.
    return base==official?auth.value("apiKey").toString():QString();
}
QString wireFor(const QStringList &endpoints,const QString &preferred) {
    if(endpoints.isEmpty())return preferred;
    const QList<QPair<QString,QString>> paths{{chat,"/chat/completions"},{messages,"/messages"},{responses,"/responses"}};
    for(const auto &p:paths)if(p.first==preferred&&endpoints.contains(p.second))return preferred;
    for(const auto &p:paths)if(endpoints.contains(p.second))return p.first;
    return {};
}
struct Catalog {
    QJsonObject entries;
    QStringList ids;
};
Catalog catalogFrom(const QJsonArray &models,const QString &wire){
    Catalog out;
    for(const auto &item:models){
        const auto obj=item.toObject();const auto id=obj.value("id").toString();
        if(!validModel(id)||out.entries.contains(id))continue;
        QStringList endpoints;for(const auto &v:obj.value("supported_endpoints").toArray())endpoints.append(v.toString());
        const auto api=wireFor(endpoints,wire);if(api.isEmpty())continue;
        QJsonObject model;
        const auto name=obj.value("name").toString();if(!name.isEmpty())model["name"]=name;
        if(api!=wire)model["api"]=api;
        if(obj.value("context_length").toInt()>0)model["contextWindow"]=obj.value("context_length");
        out.ids.append(id);out.entries[id]=model;
    }
    return out;
}
bool saveRoute(const QString &directory,const QString &base,const QString &wire,const QString &typed,
               QJsonObject models,const QString &model,QString &selection,QString &error) {
    QDir dir(directory);
    if(!dir.mkpath(".")){error="无法创建 Command Code 配置目录。";return false;}
    QLockFile lock(dir.filePath(".lqui-provider.lock"));
    if(!lock.tryLock(0)){error="正在保存其他配置，请稍后重试。";return false;}
    const auto authPath=dir.filePath("auth.json"),providersPath=dir.filePath("providers.json");
    QJsonObject auth,doc;
    if(!readObject(authPath,auth)||!readObject(providersPath,doc)){error="读取 CLI 配置失败，请检查文件内容或权限。";return false;}
    const auto key=availableKey(auth,base,typed);
    if(base==official&&key.isEmpty()){error="请填写 Command Code API Key，或先运行 cmd login。";return false;}
    // Use the normal CLI plan route when the endpoint and credentials are exactly its own.
    if(base==official&&key==auth.value("apiKey").toString()&&wire==chat&&models.contains(model)){
        selection=model;return true;
    }
    if(doc.contains("provider")&&!doc.value("provider").isObject()){error="providers.json 的 provider 字段格式不正确。";return false;}
    auto providers=doc.value("provider").toObject();
    const auto id=providerId(base);auto provider=providers.value(id).toObject();
    if(providers.contains(id)&&normalizedBase(provider.value("baseURL").toString())!=base){error="已有同名服务配置，无法覆盖。";return false;}
    if(models.isEmpty()&&provider.value("api")==wire)models=provider.value("models").toObject();
    if(!models.contains(model))models.insert(model, QJsonObject{});
    provider["baseURL"]=base;provider["api"]=wire;provider["name"]="任务栏 · "+QUrl(base).host();provider["models"]=models;
    if(key.isEmpty())provider["apiKey"]=false;else provider.remove("apiKey");
    providers[id]=provider;doc["provider"]=providers;
    if(!key.isEmpty()&&key!=storedKey(auth,base)){
        auth[id]=QJsonObject{{"type","api"},{"key",key}};
        if(!writeObject(authPath,auth)){error="无法保存此地址的 API Key。";return false;}
    }
    if(!writeObject(providersPath,doc)){error="无法保存 providers.json，请检查目录权限后重试。";return false;}
    selection=id+"/"+model;return true;
}
}

void showCommandCodeEndpoint(QWidget *owner,const QString &selectedModel,
                             const std::function<bool(const QString &)> &onSaved,const QString &configDirectory) {
    for(auto *w:QApplication::topLevelWidgets())if(w->objectName()=="commandCodeEndpoint"){w->raise();w->activateWindow();return;}
    const QString directory=configDirectory.isEmpty()?QDir::homePath()+"/.commandcode":configDirectory;
    auto *dialog=new QDialog(nullptr,Qt::Dialog|Qt::WindowStaysOnTopHint);
    QObject::connect(owner,&QObject::destroyed,dialog,&QObject::deleteLater);
    dialog->setAttribute(Qt::WA_DeleteOnClose);dialog->setWindowModality(Qt::ApplicationModal);
    dialog->setObjectName("commandCodeEndpoint");dialog->setWindowTitle("Command Code · API 地址与模型");dialog->setMinimumWidth(490);
    auto *layout=new QVBoxLayout(dialog);auto *form=new QFormLayout;layout->addLayout(form);
    auto *url=new QLineEdit(dialog);url->setObjectName("cmdEndpointUrl");url->setClearButtonEnabled(true);
    url->setPlaceholderText("https://服务地址/v1");form->addRow("API 地址（Base URL）",url);
    auto *wire=new QComboBox(dialog);wire->setObjectName("cmdEndpointWire");
    wire->addItem("OpenAI 兼容 · Chat Completions",chat);wire->addItem("OpenAI Responses",responses);wire->addItem("Anthropic Messages",messages);
    form->addRow("接口协议",wire);
    auto *key=new QLineEdit(dialog);key->setObjectName("cmdEndpointKey");key->setEchoMode(QLineEdit::Password);key->setMaxLength(4096);form->addRow("API Key",key);
    auto *row=new QHBoxLayout;auto *model=new QComboBox(dialog);model->setObjectName("cmdEndpointModel");model->setEditable(true);model->setInsertPolicy(QComboBox::NoInsert);
    model->lineEdit()->setMaxLength(256);model->lineEdit()->setPlaceholderText("获取后选择，也可以输入模型 ID");
    model->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    auto *fetch=new QPushButton("获取模型",dialog);fetch->setObjectName("fetchCmdModels");row->addWidget(model,1);row->addWidget(fetch);form->addRow("模型",row);
    auto *note=new QLabel(dialog);note->setTextFormat(Qt::PlainText);note->setWordWrap(true);note->setObjectName("cmdEndpointStatus");layout->addWidget(note);
    auto *buttons=new QDialogButtonBox(dialog);auto *save=buttons->addButton("保存配置",QDialogButtonBox::ActionRole);save->setObjectName("saveCmdEndpoint");
    buttons->addButton("关闭",QDialogButtonBox::RejectRole);layout->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::rejected,dialog,&QDialog::reject);
    QJsonObject doc;readObject(QDir(directory).filePath("providers.json"),doc);
    const auto id=selectedModel.section('/',0,0);const auto provider=doc.value("provider").toObject().value(id).toObject();
    const auto previous=normalizedBase(provider.value("baseURL").toString());
    const bool managed=!previous.isEmpty()&&id==providerId(previous)&&selectedModel.startsWith(id+"/");
    url->setText(managed?previous:official);
    auto declared=std::make_shared<QJsonObject>();
    if(managed){
        wire->setCurrentIndex(qMax(0,wire->findData(provider.value("api").toString())));
        *declared=provider.value("models").toObject();model->addItems(declared->keys());model->setCurrentText(selectedModel.mid(id.size()+1));
    }else model->setEditText(selectedModel);
    auto hint=[=]{
        key->setPlaceholderText(normalizedBase(url->text())==official?"留空使用已保存的 Key 或当前 Command Code 登录":"留空使用此地址已保存的 Key；本地服务可免密钥");
    };
    hint();note->setText("填写服务地址后获取模型。保存后，Command Code 命令行将使用所选模型。");
    QObject::connect(url,&QLineEdit::textEdited,dialog,[=]{model->clear();*declared={};key->clear();hint();note->clear();});
    QObject::connect(wire,qOverload<int>(&QComboBox::activated),dialog,[=]{*declared={};model->clear();note->clear();});
    auto *network=new QNetworkAccessManager(dialog);
    auto enable=[=](bool on){for(QWidget *w:QList<QWidget*>{url,key,wire,model,fetch,save})w->setEnabled(on);};
    QObject::connect(fetch,&QPushButton::clicked,dialog,[=]{
        const QString base=normalizedBase(url->text());if(base.isEmpty()){note->setText(endpointPolicy);return;}
        QJsonObject auth;if(!readObject(QDir(directory).filePath("auth.json"),auth)){note->setText("无法读取 Command Code 登录配置。");return;}
        const QString token=availableKey(auth,base,key->text().trimmed());
        if(token.contains(QRegularExpression("\\s"))){note->setText("API Key 中包含空白，请重新粘贴。");return;}
        const auto protocol=wire->currentData().toString();
        const auto path=(protocol==messages&&!QUrl(base).path().endsWith("/v1"))?"/v1/models":"/models";
        QNetworkRequest request{QUrl(base+path)};request.setRawHeader("Accept","application/json");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        if(!token.isEmpty()){
            if(protocol==messages)request.setRawHeader("x-api-key",token.toUtf8());
            else request.setRawHeader("Authorization","Bearer "+token.toUtf8());
        }
        if(protocol==messages)request.setRawHeader("anthropic-version","2023-06-01");
        enable(false);note->setText("正在获取模型…");auto *reply=network->get(request);
        QObject::connect(reply,&QNetworkReply::downloadProgress,reply,[reply](qint64 received,qint64 total){
            if(received>4*1024*1024||total>4*1024*1024){reply->setProperty("tooLarge",true);reply->abort();}
        });
        QTimer::singleShot(20000,reply,[reply]{if(!reply->isFinished())reply->abort();});
        QObject::connect(reply,&QNetworkReply::finished,dialog,[=]{
            reply->deleteLater();enable(true);
            const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if(reply->error()!=QNetworkReply::NoError||status<200||status>=300||reply->property("tooLarge").toBool()){
                if(status==401||status==403)note->setText(QString("认证或权限不足（HTTP %1），请检查此地址的 Key。").arg(status));
                else if(status>=300&&status<400)note->setText("服务返回了重定向，请填写最终 API 地址。");
                else if(reply->property("tooLarge").toBool())note->setText("模型列表超过 4 MiB。");
                else if(status==404)note->setText("此地址没有模型列表，请核对 Base URL，或手动填写模型 ID。");
                else note->setText(status?QString("获取模型失败（HTTP %1）。").arg(status):QStringLiteral("连接失败或超时，请检查地址和网络。"));
                return;
            }
            const auto data=QJsonDocument::fromJson(reply->readAll()).object().value("data").toArray();
            const auto catalog=catalogFrom(data,protocol);if(catalog.ids.isEmpty()){note->setText("服务没有返回模型，可手动填写模型 ID。");return;}
            const QString old=model->currentText();*declared=catalog.entries;
            model->clear();model->addItems(catalog.ids);model->setCurrentIndex(qMax(0,model->findText(old)));
            note->setText(QString("已获取 %1 个模型，选好后点击“保存配置”。").arg(catalog.ids.size()));
        });
    });
    QObject::connect(save,&QPushButton::clicked,dialog,[=]{
        const QString base=normalizedBase(url->text()),selected=model->currentText().trimmed(),typed=key->text().trimmed();
        if(base.isEmpty()){note->setText(endpointPolicy);return;}
        if(!validModel(selected)||typed.contains(QRegularExpression("\\s"))){note->setText("请检查 API 密钥和模型 ID。");return;}
        QString value,error;
        if(!saveRoute(directory,base,wire->currentData().toString(),typed,*declared,selected,value,error)){note->setText(error);return;}
        if(!onSaved(value)){note->setText("CLI 服务已保存，小站模型选择保存失败，请检查小站配置文件权限。");return;}
        key->clear();url->setText(base);note->setText("已保存 · "+selected);
    });
    // The settings host owns neither the window nor its form fields.
    LiquidDialog::install(dialog);
    dialog->show();dialog->raise();dialog->activateWindow();
}
