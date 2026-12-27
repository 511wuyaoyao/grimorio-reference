// Included in video_web.cpp to share the private WebView2 host and URL parser.
QString Traer::socialCode(const QString &text) const {
    static const QRegularExpression title(QStringLiteral(R"(^(YouTube|Instagram) - ([\w-]{1,64})(?:\.html)?$)"));
    auto m=title.match(text);
    if (m.hasMatch()) return (m.captured(1)=="YouTube"?"yt-":"ig-")+m.captured(2);
    auto url=enlace(text);
    if(url.host()=="www.youtube.com") return "yt-"+QUrlQuery(url).queryItemValue("v");
    if(url.host()=="www.instagram.com") return "ig-"+url.path().section('/',2,2);
    return {};
}
QUrl Traer::socialCover(const QString &code) {
    static const QRegularExpression valid(QStringLiteral(R"(^(yt-[\w-]{11}|ig-[\w-]{1,64})$)"));
    if(!valid.match(code).hasMatch() || m_nucleo->raiz().isEmpty()) return {};
    const auto file=m_nucleo->raiz()+"/cache/social/"+QString::fromLatin1(code.toUtf8().toHex())+".jpg";
    if (QFile::exists(file)) return QUrl::fromLocalFile(file);
    if(code.startsWith("yt-")) requestSocialCover(code,QUrl("https://i.ytimg.com/vi/"+code.mid(3)+"/hqdefault.jpg"));
    return {};
}
void Traer::requestSocialCover(const QString &code,const QUrl &image) {
    const auto host=image.host();
    if (code.isEmpty() || m_nucleo->raiz().isEmpty() || qEnvironmentVariableIsSet("GRIMORIO_SIN_RED") ||
        image.scheme()!="https" || !image.userInfo().isEmpty() || image.port()!=-1 ||
        !(code.startsWith("yt-") ? host=="i.ytimg.com" : host.endsWith(".cdninstagram.com") || host.endsWith(".fbcdn.net"))) return;
    const auto dir=m_nucleo->raiz()+"/cache/social";
    const auto filename=QString::fromLatin1(code.toUtf8().toHex());
    auto now=QDateTime::currentMSecsSinceEpoch();
    if(m_socialRequests.value(code)>now || QFile::exists(dir+"/"+filename+".jpg")) return;
    m_socialRequests[code]=now+90000;
    QNetworkRequest req(image);
    req.setTransferTimeout(12000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    auto *reply=m_red->get(req);
    reply->setReadBufferSize(8*1024*1024+1);
    connect(reply,&QIODevice::readyRead,reply,[reply]{if(reply->bytesAvailable()>8*1024*1024)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,dir,code,filename]{
        reply->deleteLater();
        if(reply->error()==QNetworkReply::NoError && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200 &&
           reply->header(QNetworkRequest::ContentTypeHeader).toString().startsWith("image/") &&
           NetworkCovers::store(dir,filename,reply->readAll())) {
            m_socialRequests.remove(code);
            emit socialCoverReady(code);
        }
    });
}

#ifdef Q_OS_WIN
namespace {
struct CollectionBar {
    VideoWeb *web;
    QLabel *label;
    QHBoxLayout *layout;
    CollectionBar(const QUrl &url,const QString &hint):web(new VideoWeb(url)) {
        auto bar=new QWidget(web);
        layout=new QHBoxLayout(bar);
        label=new QLabel(hint,bar);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        layout->addWidget(label,1);
        web->setToolbar(bar);
    }
    QPushButton *button(const QString &name) {
        auto b=new QPushButton(name);
        layout->addWidget(b);
        return b;
    }
};
}
#endif

void Traer::openCollection(const QString &platform,const QString &folder) {
    showCollection(platform,folder,false);
}
void Traer::showCollection(const QString &platform,const QString &folder,bool login) {
#ifdef Q_OS_WIN
    if(platform!="youtube" && platform!="instagram") return;
    const bool yt=platform=="youtube";
    QString key;
    if(!folder.isEmpty()){
        QFile file(m_nucleo->raiz()+"/social-collections.json");
        if(file.open(QIODevice::ReadOnly)){
            const auto map=QJsonDocument::fromJson(file.readAll()).object();
            for(auto it=map.begin();it!=map.end();++it)
                if(it.key().startsWith(platform+":") && it.value().toString()==folder) key=it.key().section(':',1);
        }
        if(!QRegularExpression("^[A-Za-z0-9_-]{1,128}$").match(key).hasMatch()) return;
    }
    QUrl url(yt ? (key.isEmpty()?QString("https://www.youtube.com/feed/playlists"):"https://www.youtube.com/playlist?list="+key)
                      : QString("https://www.instagram.com/"));
    if(login) url=QUrl(yt ? "https://www.youtube.com/signin?next=%2Ffeed%2Fplaylists"
                          : "https://www.instagram.com/accounts/login/");
    if(!yt && !key.isEmpty()){
        const auto saved=QSettings().value("instagram/lists/"+key).toString();
        if(saved.startsWith("/") && saved.endsWith("/"+key+"/")) url.setPath(saved);
    }
    CollectionBar bar(url,yt?QStringLiteral("登录后打开播放列表，向下滚动加载作品，再读取。"):QStringLiteral("登录后进入个人主页 → 已保存 → 具体收藏集，再读取。"));
    auto read=bar.button(QStringLiteral("读取已加载作品"));
    auto watch=bar.button(QStringLiteral("跟随滚动"));
    watch->setCheckable(true);
    auto review=bar.button(QStringLiteral("核对缺失"));
    review->setEnabled(false);
    struct Session {
        QString list, name;
        QSet<QString> seen;
        QJsonArray pending;
        quint64 ticket=0, reviewTicket=0;
    };
    const auto state=std::make_shared<Session>();
    connect(review,&QPushButton::clicked,bar.web,[=]{
        if(state->seen.isEmpty() || !read->isEnabled()) return;
        watch->setChecked(false);
        QJsonArray links;
        for(const auto &link:state->seen) links.append(link);
        state->reviewTicket=m_nucleo->socialCommand({{"cmd","review_collection"},{"platform",platform},{"key",state->list},{"links",links}});
    });
    connect(m_nucleo,&Nucleo::collectionReview,bar.web,[=](quint64 ticket,QJsonObject data){
        if(!ticket || state->reviewTicket!=ticket || data["key"].toString()!=state->list) return;
        state->reviewTicket=0;
        auto missing=data["missing"].toArray();
        if(missing.isEmpty()){bar.label->setText(QStringLiteral("本次已读到列表中的所有本地作品。"));return;}
        auto dialog=new QDialog(bar.web);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(QStringLiteral("核对本地关联 · ")+state->name);
        auto layout=new QVBoxLayout(dialog);
        layout->addWidget(new QLabel(QStringLiteral("本次未读到 %1 条，可能尚未加载。只勾选已确认从网站移出的作品。\n仅解除所选本地列表关联，不删除卡片，不改网站。").arg(missing.size())));
        auto list=new QListWidget;
        layout->addWidget(list);
        for(const auto &v:missing){
            const auto row=v.toObject();
            auto item=new QListWidgetItem(row["title"].toString()+"  ·  "+row["url"].toString(),list);
            item->setCheckState(Qt::Unchecked);
            item->setData(Qt::UserRole,row["id"].toString());
        }
        auto buttons=new QDialogButtonBox(QDialogButtonBox::Cancel);
        auto apply=buttons->addButton(QStringLiteral("解除所选关联"),QDialogButtonBox::AcceptRole);
        layout->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::rejected,dialog,&QDialog::reject);
        connect(apply,&QPushButton::clicked,dialog,[=]{
            QJsonArray ids;
            for(int i=0;i<list->count();++i)
                if(list->item(i)->checkState()==Qt::Checked) ids.append(list->item(i)->data(Qt::UserRole).toString());
            if(!ids.isEmpty()) m_nucleo->socialCommand({{"cmd","detach_collection"},{"platform",platform},{"key",data["key"]},{"folder",data["folder"]},{"ids",ids}});
            dialog->accept();
        });
        dialog->resize(670,420);
        dialog->open();
    });
    auto timer=new QTimer(bar.web);
    timer->setInterval(2400);
    connect(timer,&QTimer::timeout,read,&QPushButton::click);
    connect(watch,&QPushButton::toggled,bar.web,[=](bool on){
        if(on) {timer->start(); read->click();} else timer->stop();
    });
    connect(m_nucleo,&Nucleo::mcpEvent,bar.web,[=](const QJsonObject &event){
        if(!state->ticket || state->ticket!=quint64(event["cmd"].toInteger())) return;
        state->ticket=0;
        if(event["tipo"]=="hecho"){
            for(auto link:state->pending) state->seen.insert(link.toString());
        } else watch->setChecked(false);
        state->pending={};
        review->setEnabled(!state->seen.isEmpty());
        read->setEnabled(true);
        bar.label->setText(event["mensaje"].toString()+QStringLiteral("  ·  本次累计 %1 条").arg(state->seen.size()));
    });
    auto web=bar.web;
    connect(this,&QObject::destroyed,web,&QWidget::close);
    connect(read,&QPushButton::clicked,this,[=]{
        read->setEnabled(false);
        web->readPage(":/"+platform+"/read.js",[=,guard=QPointer<VideoWeb>(web),self=QPointer<Traer>(this)](QJsonArray rows){
            if(!guard || !self) return;
            if(rows.size()<3 || (!key.isEmpty() && rows.at(0).toString()!=key)){
                watch->setChecked(false);
                read->setEnabled(true);
                bar.label->setText(QStringLiteral("未识别到匹配的列表和作品，请打开具体列表后重试。"));return;
            }
            const auto remote=rows.takeAt(0).toString();
            const auto suggestion=rows.takeAt(0).toString();
            if(state->list!=remote){
                if(!state->list.isEmpty()) watch->setChecked(false);
                bool ok=false;
                const auto name=QInputDialog::getText(web,QStringLiteral("添加到参考库"),
                    QStringLiteral("已加载 %1 条。请输入网站列表原名，移动时会核对。每批最多 500 条。").arg(rows.size()),
                    QLineEdit::Normal,suggestion,&ok).trimmed();
                if(!guard || !self) return;
                if(!ok || name.isEmpty()){watch->setChecked(false);read->setEnabled(true);return;}
                if(!yt){
                    const auto path=rows.at(0).toObject()["listPath"].toString();
                    if(path.startsWith("/") && path.endsWith("/"+remote+"/")) QSettings().setValue("instagram/lists/"+remote,path);
                }
                state->list=remote;
                state->name=name;
                state->seen.clear();
            }
            QJsonArray links;
            for(const auto &row:rows){
                auto obj=row.toObject();
                auto link=obj["url"].toString();
                if(state->seen.contains(link) || link.isEmpty() || enlace(link).toString()!=link) continue;
                if(links.size()==500) break;
                links.append(link);
                if(!yt) requestSocialCover(socialCode(link),QUrl(obj["cover"].toString()));
            }
            if(links.isEmpty()){
                read->setEnabled(true);
                bar.label->setText(QStringLiteral("本次已读取 %1 条，当前没有新作品。").arg(state->seen.size()));
                return;
            }
            state->pending=links;
            state->ticket=m_nucleo->socialCommand({{"cmd","read_collection"},{"platform",platform},{"key",remote},{"name",state->name},{"links",links}});
            bar.label->setText(QStringLiteral("正在合并 %1 条作品…").arg(links.size()));
        });
    });
#else
    Q_UNUSED(platform); Q_UNUSED(folder); Q_UNUSED(login);
#endif
}

void Traer::moveCollection(QJsonObject plan) {
#ifdef Q_OS_WIN
    auto url=enlace(plan["url"].toString());
    if(url.isEmpty() || url.toString()!=plan["url"].toString()) return;
    CollectionBar bar(url,QStringLiteral("请打开网站的保存列表，核对账号和目录。%1 → %2").arg(plan["a"].toString(),plan["b"].toString()));
    auto web=bar.web;
    connect(this,&QObject::destroyed,web,&QWidget::close);
    auto add=bar.button(QStringLiteral("① 加入目标"));
    auto remove=bar.button(QStringLiteral("② 移出来源"));
    remove->setEnabled(false);
    auto verify=bar.button(QStringLiteral("核对并同步"));
    auto run=[=](QString action){
        QJsonObject args=plan;
        args["action"]=action;
        add->setEnabled(false); remove->setEnabled(false); verify->setEnabled(false);
        web->readPage(":/core/collectionMove.js",[=,self=QPointer<Traer>(this)](QJsonArray result){
            if(!self) return;
            const auto status=result.at(0).toString();
            verify->setEnabled(true);
            add->setEnabled(true);
            remove->setEnabled(status=="both");
            if(status=="done" && action=="verify"){
                m_nucleo->socialCommand({{"cmd","commit_collection"},{"proof",plan}});
                web->close();
                return;
            }
            bar.label->setText(status=="both"?QStringLiteral("目标已勾选，可移出来源。"):
                status=="added" || status=="removed" || status=="done" ? QStringLiteral("请保存并重新打开网站列表，再点核对并同步。"):
                status=="source"?QStringLiteral("来源已勾选，目标尚未勾选。"):QStringLiteral("无法唯一核对两个列表。请打开该作品的保存菜单并检查列表名称。"));
        },args);
    };
    connect(add,&QPushButton::clicked,this,[=]{run("add");});
    connect(remove,&QPushButton::clicked,this,[=]{run("remove");});
    connect(verify,&QPushButton::clicked,this,[=]{run("verify");});
#else
    Q_UNUSED(plan);
#endif
}
