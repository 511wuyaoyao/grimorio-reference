#include "nucleo.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QMetaObject>
#include <QTimer>
#include <algorithm>
#include <functional>

Nucleo::Nucleo(QObject *padre) : QObject(padre) {
#ifdef Q_OS_WIN
    auto *poll=new QTimer(this);
    poll->setInterval(3600000);
    connect(poll,&QTimer::timeout,this,[this]{ runDouyin(true); });
    connect(this,&Nucleo::listo,this,[this,poll]{
        poll->start();
        QTimer::singleShot(30000,this,[this]{runDouyin(true);});
    });
#endif
}

Nucleo::~Nucleo()
{
    // Parar antes de morir: el hilo trabajador tiene un puntero a este objeto y
    // `grim_parar` no vuelve hasta que ese hilo ha terminado.
    if (m_n) grim_parar(m_n);
}

bool Nucleo::abrir(const QString &ruta)
{
    if (m_n) {
        grim_parar(m_n);
        m_n = nullptr;
    }
    m_n = grim_iniciar(ruta.toUtf8().constData(), &Nucleo::recibir, this);
    return m_n != nullptr;
}

void Nucleo::recibir(void *usuario, const uint8_t *json, uint32_t len)
{
    auto *self = static_cast<Nucleo *>(usuario);
    const auto event = QJsonDocument::fromJson(QByteArray::fromRawData(reinterpret_cast<const char *>(json), int(len))).object();
    // Cola, no llamada directa: esto corre en el hilo del núcleo y todo lo que
    // hay al otro lado (modelo, ventana, QML) es del hilo de interfaz.
    QMetaObject::invokeMethod(self, [self,event]{ self->procesar(event); }, Qt::QueuedConnection);
}

void Nucleo::updateMembers()
{
    QStringList items;
    for (const auto &item : m_members.value(m_focusFolder).toArray()) items.append(item.toString());
    emit focusMembers(items);
}

void Nucleo::procesar(const QJsonObject &ev)
{
    const QString tipo = ev.value(QStringLiteral("tipo")).toString();
    const auto ticket = quint64(ev.value("cmd").toInteger());
    // A queued result for an earlier view cannot complete newer navigation.
    if (tipo == "vista" && m_viewTicket && ticket < m_viewTicket) return;
    if (ticket && ticket == m_viewTicket && (tipo=="vista" || tipo=="error")) {
        m_viewTicket = 0;
        emit folderLoadingChanged();
    }
    if ((tipo=="hecho" || tipo=="error") && m_edits.remove(ticket)) {
        emit pendingEditsChanged();
        emit editFinished(tipo=="hecho",ev.value("mensaje").toString());
    }
    if (tipo=="douyin_catalog") {
        emit douyinCatalog(ev["cards"].toObject());
        return;
    }
    if (tipo=="douyin_queue") {
        const auto count=ev["count"].toInt();
        const auto revision=++m_douyinRevision;
        m_douyinDeferred=false;
        m_douyinStatus=count?QStringLiteral("抖音 · 待同步 %1 条移动").arg(count):QStringLiteral("抖音 · 待提交移动已抵消");
        emit douyinChanged();
        if(count) QTimer::singleShot(15000,this,[this,revision]{
            if(revision!=m_douyinRevision) return;
            if(douyinBusy()) m_douyinDeferred=true;
            else runDouyin(true);
        });
        return;
    }
    if (tipo=="douyin_folders") {
        const auto folders=ev["folders"].toObject();
        const auto moves=ev["moves"].toObject();
        if (folders!=m_douyinFolders || moves!=m_douyinMoves) {
            m_douyinFolders=folders;
            m_douyinMoves=moves;
            emit douyinChanged();
        }
        return;
    }
    if (m_douyinTicket && quint64(ev["cmd"].toInteger())==m_douyinTicket &&
        (tipo=="error" || tipo=="hecho")) {
        m_douyinTicket=0;
        m_douyinStatus=ev["mensaje"].toString();
        emit douyinChanged();
    }
    if (tipo == "collection_review") { emit collectionReview(ticket,ev["review"].toObject()); return; }
    if (tipo == "collection_plan") { emit collectionPlan(ev["plan"].toObject()); return; }
    if (tipo == "bili_queue") emit cambioParaBili(ev);
    if (tipo == "mcp" || tipo == "error" || tipo == "hecho") emit mcpEvent(ev);

    if (tipo == "bili_preferences") {
        emit biliPreferencesChanged();
    } else if (tipo == QLatin1String("bili_catalog")) {
        emit biliCatalog(ev["cards"].toObject());
    } else if (tipo == QLatin1String("bili")) {
        emit planBili(ev);
    } else if (tipo == QLatin1String("listo")) {
        m_nombre = ev.value(QStringLiteral("nombre")).toString();
        m_raiz = ev.value(QStringLiteral("raiz")).toString();
        m_total = ev.value(QStringLiteral("total")).toInt();
        emit totalCambio();
        emit nombreCambio();
        emit listo();
    } else if (tipo == QLatin1String("nombre")) {
        m_nombre = ev.value(QStringLiteral("nombre")).toString();
        emit nombreCambio();
    } else if (tipo == QLatin1String("vista")) {
        emit vistaNueva(ev.value(QStringLiteral("n")).toInt());
    } else if (tipo == QLatin1String("carpetas")) {
        m_tirados = ev.value(QStringLiteral("papelera")).toInt();
        m_adultos = ev.value(QStringLiteral("adultos")).toInt();
        m_reparto = ev.value(QStringLiteral("reparto")).toArray().toVariantList();
        const int antes = m_total;
        m_total = ev.value(QStringLiteral("total")).toInt();
        if (antes != m_total) emit totalCambio();
        m_members = ev.value("members").toObject();
        updateMembers();
        reconstruirCarpetas(ev);
        emit carpetasCambiaron();
    } else if (tipo == QLatin1String("busquedas")) {
        m_busquedas = ev.value(QStringLiteral("lista")).toArray().toVariantList();
        emit busquedasCambiaron();
    } else if (tipo == QLatin1String("item")) {
        QVariantMap estado = ev.toVariantMap();
        estado.remove(QStringLiteral("tipo"));
        estado.remove(QStringLiteral("cmd"));
        emit itemCambiado(ev.value(QStringLiteral("id")).toString(), estado);
    } else if (tipo == QLatin1String("sugerencias")) {
        // Solo las de lo último pedido: al pasar deprisa por la galería llegan
        // respuestas de elementos que ya no están elegidos.
        if (ev.value(QStringLiteral("ids")).toVariant().toStringList() == m_sugerenciasPara) {
            m_sugerencias = ev.value(QStringLiteral("lista")).toArray().toVariantList();
            emit sugerenciasCambio();
        }
    } else if (tipo == QLatin1String("ficha")) {
        m_ficha = ev.toVariantMap();
        m_ficha.remove(QStringLiteral("tipo"));
        m_ficha.remove(QStringLiteral("cmd"));
        emit fichaCambio();
    } else if (tipo == QLatin1String("etiquetas")) {
        m_etiquetas.clear();
        for (const QJsonValue &v : ev.value(QStringLiteral("lista")).toArray()) {
            const QJsonObject o = v.toObject();
            m_etiquetas.append(QVariantMap {
                { QStringLiteral("nombre"), o.value(QStringLiteral("nombre")).toString() },
                { QStringLiteral("n"), o.value(QStringLiteral("n")).toInt() },
            });
        }
        emit etiquetasCambiaron();
    } else if (tipo == QLatin1String("todas_etiquetas")) {
        m_todasEtiquetas = ev.value(QStringLiteral("lista")).toArray().toVariantList();
        emit todasEtiquetasCambiaron();
    } else if (tipo == QLatin1String("vigiladas")) {
        m_vigiladas = ev.value(QStringLiteral("lista")).toArray().toVariantList();
        emit vigiladasCambiaron();
    } else if (tipo == QLatin1String("grupos")) {
        m_grupos = ev.value(QStringLiteral("lista")).toArray().toVariantList();
        m_colorEtiqueta.clear();
        for (const QVariant &g : std::as_const(m_grupos)) {
            const QVariantMap m = g.toMap();
            const QString color = m.value(QStringLiteral("color")).toString();
            for (const QVariant &t : m.value(QStringLiteral("etiquetas")).toList())
                m_colorEtiqueta.insert(t.toString(), color);
        }
        emit gruposCambiaron();
    } else if (tipo == QLatin1String("registro")) {
        m_deshacer = ev.value(QStringLiteral("deshacer")).toString();
        m_rehacer = ev.value(QStringLiteral("rehacer")).toString();
        emit registroCambio();
    } else if (tipo == QLatin1String("estimacion")) {
        QVariantMap e = ev.toVariantMap();
        e.remove(QStringLiteral("tipo"));
        e.remove(QStringLiteral("cmd"));
        emit estimacion(e);
    } else if (tipo == QLatin1String("importado")) {
        QVariantMap r = ev.toVariantMap();
        r.remove(QStringLiteral("tipo"));
        emit importado(r);
    } else if (tipo == QLatin1String("sugerencia_pila")) {
        emit sugerenciaPila(ev.value(QStringLiteral("pares")).toArray().toVariantList());
    } else if (tipo == QLatin1String("progreso")) {
        emit progreso(ev.value(QStringLiteral("que")).toString(),
                      ev.value(QStringLiteral("hechos")).toInt(),
                      ev.value(QStringLiteral("total")).toInt());
    } else if (tipo == QLatin1String("hecho")) {
        auto change=m_folderChanges.take(ev.value("cmd").toInteger());
        if (!change.isEmpty()) emit cambioParaBili(change);
        const QString m = ev.value(QStringLiteral("mensaje")).toString();
        // Un "hecho" sin mensaje es una acción que se ve sola —una estrella que
        // cambia— y no merece ocupar la barra de estado.
        if (!m.isEmpty()) {
            m_ultimoAviso = m;
            emit aviso(m, false);
        }
    } else if (tipo == QLatin1String("error")) {
        m_folderChanges.remove(ev.value("cmd").toInteger());
        m_ultimoAviso = ev.value(QStringLiteral("mensaje")).toString();
        emit aviso(m_ultimoAviso, true);
    }
}

namespace {

struct Cruda {
    QString id, nombre, padre, color, source;
    bool indice = false;
    qint64 pos = 0;
    int propios = 0;
};

} // namespace

void Nucleo::reconstruirCarpetas(const QJsonObject &ev)
{
    QHash<QString, Cruda> porId;
    QList<QString> orden;
    const QJsonObject conteos = ev.value(QStringLiteral("conteos")).toObject();
    for (const QJsonValue &v : ev.value(QStringLiteral("arbol")).toArray()) {
        const QJsonObject o = v.toObject();
        Cruda c;
        c.id = o.value(QStringLiteral("id")).toString();
        c.nombre = o.value(QStringLiteral("nombre")).toString();
        c.padre = o.value(QStringLiteral("padre")).toString();
        c.color = o.value(QStringLiteral("color")).toString();
        c.indice = o.value("indice").toBool();
        c.source = o.value("source").toString();
        c.pos = qint64(o.value(QStringLiteral("pos")).toDouble());
        c.propios = conteos.value(c.id).toInt();
        porId.insert(c.id, c);
        orden.append(c.id);
    }

    // Cuenta acumulada: lo propio más todo lo que cuelga. Es lo que espera
    // quien mira la barra lateral, y calcularlo aquí evita que QML lo recorra
    // en cada repintado.
    QHash<QString, int> totales;
    for (const QString &id : orden) totales.insert(id, porId.value(id).propios);
    for (const QString &id : orden) {
        const int propios = porId.value(id).propios;
        if (propios == 0) continue;
        QString p = porId.value(id).padre;
        // El contador de saltos es el seguro contra un ciclo en el archivo:
        // sin él, dos carpetas que se apuntan la una a la otra cuelgan la
        // ventana en vez de dar una cuenta rara.
        int saltos = 0;
        while (!p.isEmpty() && saltos++ <= orden.size()) {
            totales[p] += propios;
            p = porId.value(p).padre;
        }
    }

    // Aplanar en orden de pintado: cada rama entera antes de la siguiente.
    m_carpetas.clear();
    std::function<void(const QString &, int)> bajar = [&](const QString &padre, int nivel) {
        QList<Cruda> hijas;
        for (const QString &id : orden) {
            const Cruda &c = porId[id];
            if (c.padre == padre) hijas.append(c);
        }
        std::sort(hijas.begin(), hijas.end(), [](const Cruda &a, const Cruda &b) {
            if (a.pos != b.pos) return a.pos < b.pos;
            return a.nombre.localeAwareCompare(b.nombre) < 0;
        });
        for (const Cruda &c : hijas) {
            QVariantMap m;
            m[QStringLiteral("id")] = c.id;
            m[QStringLiteral("nombre")] = c.nombre;
            m[QStringLiteral("padre")] = c.padre;
            m[QStringLiteral("color")] = c.color;
            m[QStringLiteral("indice")] = c.indice;
            m[QStringLiteral("source")] = c.source;
            m[QStringLiteral("nivel")] = nivel;
            m[QStringLiteral("cuenta")] = totales.value(c.id);
            m[QStringLiteral("propios")] = c.propios;
            m_carpetas.append(m);
            bajar(c.id, nivel + 1);
        }
    };
    bajar(QString(), 0);
}

// ------------------------------------------------------------------ comandos

quint64 Nucleo::mandar(const QJsonObject &o)
{
    if (!m_n) return 0;
    const auto cmd = o.value("cmd").toString();
    const QByteArray bytes = QJsonDocument(o).toJson(QJsonDocument::Compact);
    const auto ticket=grim_mandar(m_n, reinterpret_cast<const uint8_t *>(bytes.constData()),
                                  uint32_t(bytes.size()));
    if (ticket && (cmd == "carpetas_de_elementos" || cmd == "crear_carpeta" || cmd == "renombrar_carpeta" || cmd == "importar"))
        m_folderChanges.insert(ticket,o);
    if (cmd=="carpetas_de_elementos" || cmd=="mover_carpeta" || cmd=="crear_proyecto" || cmd=="crear_indice" || cmd=="crear_carpeta") {
        if (ticket) {
            m_edits.insert(ticket,cmd);
            emit pendingEditsChanged();
        } else emit editFinished(false,QStringLiteral("操作未提交，请检查素材库"));
    }
    return ticket;
}

namespace {

QJsonArray deLista(const QStringList &l)
{
    QJsonArray a;
    for (const QString &s : l) a.append(s);
    return a;
}

} // namespace

void Nucleo::consultar(const QVariantMap &q, const QString &filtro)
{
    QJsonObject o { { QStringLiteral("cmd"), QStringLiteral("consulta") },
                    { QStringLiteral("q"), QJsonObject::fromVariantMap(q) } };
    if (!filtro.trimmed().isEmpty()) o[QStringLiteral("filtro")] = filtro;
    const auto folder = q.value("folder").toString();
    const bool changed = folder != m_focusFolder;
    const auto ticket = mandar(o);
    if (changed || m_viewTicket) {
        m_viewTicket = ticket;
        emit folderLoadingChanged();
    }
    if (changed) {
        m_focusFolder = folder;
        updateMembers();
    }
}

void Nucleo::guardarBusqueda(const QString &nombre, const QString &consulta)
{
    // Sin filtros vale: se crea la carpeta y se le ponen dentro.
    if (nombre.trimmed().isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("guardar_busqueda") },
             { QStringLiteral("nombre"), nombre.trimmed() },
             { QStringLiteral("consulta"), consulta.trimmed() } });
}

void Nucleo::renombrarBusqueda(const QString &id, const QString &nombre)
{
    if (id.isEmpty() || nombre.trimmed().isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("renombrar_busqueda") },
             { QStringLiteral("id"), id },
             { QStringLiteral("nombre"), nombre.trimmed() } });
}

void Nucleo::cambiarBusqueda(const QString &id, const QString &consulta)
{
    if (id.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("cambiar_busqueda") },
             { QStringLiteral("id"), id },
             { QStringLiteral("consulta"), consulta.trimmed() } });
}

void Nucleo::borrarBusqueda(const QString &id)
{
    if (id.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("borrar_busqueda") },
             { QStringLiteral("id"), id } });
}

void Nucleo::renombrarEnLote(const QStringList &ids, const QString &patron, int inicio)
{
    if (ids.isEmpty() || patron.trimmed().isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("renombrar_en_lote") },
             { QStringLiteral("ids"), deLista(ids) },
             { QStringLiteral("patron"), patron },
             { QStringLiteral("inicio"), qMax(0, inicio) } });
}

void Nucleo::quitarCopiasExactas()
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("quitar_copias_exactas") } });
}

void Nucleo::crearProyecto(const QString &nombre)
{
    mandar({{"cmd","crear_proyecto"},{"nombre",nombre}});
}

void Nucleo::crearIndice(const QString &nombre)
{
    mandar({{"cmd","crear_indice"},{"nombre",nombre}});
}

void Nucleo::crearCarpeta(const QString &nombre, const QString &padre)
{
    QJsonObject o { { QStringLiteral("cmd"), QStringLiteral("crear_carpeta") },
                    { QStringLiteral("nombre"), nombre } };
    if (!padre.isEmpty()) o[QStringLiteral("padre")] = padre;
    mandar(o);
}

void Nucleo::renombrarBiblioteca(const QString &nombre)
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("renombrar_biblioteca") },
             { QStringLiteral("nombre"), nombre } });
}

void Nucleo::renombrarCarpeta(const QString &id, const QString &nombre)
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("renombrar_carpeta") },
             { QStringLiteral("id"), id },
             { QStringLiteral("nombre"), nombre } });
}

void Nucleo::colorCarpeta(const QString &id, const QString &color)
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("color_carpeta") },
             { QStringLiteral("id"), id },
             { QStringLiteral("color"), color } });
}

void Nucleo::moverCarpeta(const QString &id, const QString &padre, const QString &antesDe)
{
    QJsonObject o { { QStringLiteral("cmd"), QStringLiteral("mover_carpeta") },
                    { QStringLiteral("id"), id } };
    // Sin padre significa "a la raíz", no "no cambiar": por eso va explícito.
    o[QStringLiteral("padre")] = padre.isEmpty() ? QJsonValue() : QJsonValue(padre);
    // Sin hermana significa "la última", que es lo que hace soltar sobre una
    // carpeta en vez de entre dos.
    o[QStringLiteral("antes_de")] = antesDe.isEmpty() ? QJsonValue() : QJsonValue(antesDe);
    mandar(o);
}

void Nucleo::borrarCarpeta(const QString &id)
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("borrar_carpeta") },
             { QStringLiteral("id"), id } });
}

void Nucleo::moverAcarpeta(const QStringList &ids, const QString &carpeta)
{
    if (ids.isEmpty() || carpeta.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("carpetas_de_elementos") },
             { QStringLiteral("ids"), deLista(ids) },
             { QStringLiteral("anadir"), deLista({ carpeta }) } });
}

void Nucleo::sacarDeCarpeta(const QStringList &ids, const QString &carpeta)
{
    if (ids.isEmpty() || carpeta.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("carpetas_de_elementos") },
             { QStringLiteral("ids"), deLista(ids) },
             { QStringLiteral("quitar"), deLista({ carpeta }) } });
}

void Nucleo::moverEntreCarpetas(const QStringList &ids, const QString &de, const QString &a)
{
    if (ids.isEmpty() || a.isEmpty() || de == a) return;
    QJsonObject o { { QStringLiteral("cmd"), QStringLiteral("carpetas_de_elementos") },
                    { QStringLiteral("ids"), deLista(ids) },
                    { QStringLiteral("anadir"), deLista({ a }) } };
    // Only an index can give up a membership when dropping into an index.
    bool fromIndex=false, toIndex=false;
    for (const auto &row : m_carpetas) {
        const auto folder = row.toMap();
        if (!folder.value("indice").toBool()) continue;
        const auto id = folder.value("id").toString();
        fromIndex |= id == de;
        toIndex |= id == a;
    }
    for (const auto &row:m_carpetas) {
        const auto f=row.toMap();
        const auto platform=f.value("source").toString();
        if (f.value("id").toString()!=a || (platform!="youtube" && platform!="instagram")) continue;
        if (ids.size()!=1) { emit aviso(QStringLiteral("请每次移动一条作品，逐条核对网站变更"),true); return; }
        mandar({{"cmd","plan_collection"},{"id",ids.first()},{"from",de},{"to",a}});
        return;
    }
    if (toIndex && !fromIndex) return moverAcarpeta(ids,a);
    if (!de.isEmpty()) o[QStringLiteral("quitar")] = deLista({ de });
    mandar(o);
}

void Nucleo::estrellas(const QStringList &ids, int valor)
{
    if (ids.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("estrellas") },
             { QStringLiteral("ids"), deLista(ids) },
             { QStringLiteral("valor"), qBound(0, valor, 5) } });
}

void Nucleo::etiquetar(const QStringList &ids, const QStringList &anadir,
                       const QStringList &quitar)
{
    if (ids.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("etiquetar") },
             { QStringLiteral("ids"), deLista(ids) },
             { QStringLiteral("anadir"), deLista(anadir) },
             { QStringLiteral("quitar"), deLista(quitar) } });
}

void Nucleo::nota(const QString &id, const QString &texto)
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("nota") },
             { QStringLiteral("id"), id },
             { QStringLiteral("texto"), texto } });
}

void Nucleo::renombrar(const QString &id, const QString &nombre)
{
    if (id.isEmpty() || nombre.trimmed().isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("renombrar") },
             { QStringLiteral("id"), id },
             { QStringLiteral("nombre"), nombre.trimmed() } });
}

void Nucleo::papelera(const QStringList &ids, bool dentro, bool conVersiones)
{
    if (ids.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("papelera") },
             { QStringLiteral("ids"), deLista(ids) },
             { QStringLiteral("dentro"), dentro },
             { QStringLiteral("con_versiones"), conVersiones } });
}

void Nucleo::apilar(const QString &principal, const QStringList &ids)
{
    if (principal.isEmpty() || ids.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("apilar") },
             { QStringLiteral("principal"), principal },
             { QStringLiteral("ids"), deLista(ids) } });
}

void Nucleo::desapilar(const QStringList &ids)
{
    if (ids.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("desapilar") },
             { QStringLiteral("ids"), deLista(ids) } });
}

void Nucleo::hacerPrincipal(const QString &id)
{
    if (id.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("hacer_principal") },
             { QStringLiteral("id"), id } });
}

void Nucleo::estimarVersion(const QString &id, const QString &formato, int calidad, int lado)
{
    if (id.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("estimar_version") },
             { QStringLiteral("id"), id },
             { QStringLiteral("formato"), formato },
             { QStringLiteral("calidad"), qBound(1, calidad, 100) },
             { QStringLiteral("lado"), qMax(0, lado) } });
}

void Nucleo::anadirVersion(const QString &id, const QString &ruta, const QString &recorte)
{
    if (id.isEmpty() || ruta.isEmpty()) return;
    QJsonObject o { { QStringLiteral("cmd"), QStringLiteral("anadir_version") },
                    { QStringLiteral("id"), id },
                    { QStringLiteral("ruta"), ruta } };
    if (!recorte.isEmpty()) o.insert(QStringLiteral("recorte"), recorte);
    mandar(o);
}

void Nucleo::anadirTramo(const QString &id, const QString &ruta, double desdeMs, double hastaMs,
                         bool exacto, bool suelto)
{
    if (id.isEmpty() || ruta.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("anadir_version") },
             { QStringLiteral("id"), id },
             { QStringLiteral("ruta"), ruta },
             { QStringLiteral("suelto"), suelto },
             { QStringLiteral("tramo"),
               QJsonObject { { QStringLiteral("desde_ms"), qint64(desdeMs) },
                             { QStringLiteral("hasta_ms"), qint64(hastaMs) },
                             { QStringLiteral("exacto"), exacto } } } });
}

void Nucleo::anadirFotograma(const QString &id, const QString &ruta, double ms)
{
    if (id.isEmpty() || ruta.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("anadir_version") },
             { QStringLiteral("id"), id },
             { QStringLiteral("ruta"), ruta },
             { QStringLiteral("suelto"), true },
             { QStringLiteral("fotograma"), qint64(ms) } });
}

void Nucleo::apilarGrupos(const QVariantList &grupos)
{
    if (grupos.isEmpty()) return;
    QJsonArray lista;
    for (const QVariant &g : grupos) {
        const QVariantMap m = g.toMap();
        lista.append(QJsonObject {
            { QStringLiteral("principal"), m.value(QStringLiteral("principal")).toString() },
            { QStringLiteral("ids"), deLista(m.value(QStringLiteral("ids")).toStringList()) } });
    }
    mandar({ { QStringLiteral("cmd"), QStringLiteral("apilar_grupos") },
             { QStringLiteral("grupos"), lista } });
}

void Nucleo::crearVersion(const QString &id, const QString &formato, int calidad, int lado)
{
    if (id.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("crear_version") },
             { QStringLiteral("id"), id },
             { QStringLiteral("formato"), formato },
             { QStringLiteral("calidad"), qBound(1, calidad, 100) },
             { QStringLiteral("lado"), qMax(0, lado) } });
}

void Nucleo::marcarAdulto(const QStringList &ids, bool si)
{
    if (ids.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("adulto") },
             { QStringLiteral("ids"), deLista(ids) },
             { QStringLiteral("si"), si } });
}

void Nucleo::girar(const QStringList &ids, int grados)
{
    if (ids.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("girar") },
             { QStringLiteral("ids"), deLista(ids) },
             { QStringLiteral("grados"), grados } });
}

void Nucleo::borrarParaSiempre(const QStringList &ids)
{
    if (ids.isEmpty()) return;
    emit releaseTrashMedia(ids);
    mandar({ { QStringLiteral("cmd"), QStringLiteral("borrar_para_siempre") },
             { QStringLiteral("ids"), deLista(ids) } });
}

void Nucleo::rehacerMiniaturas(const QStringList &ids)
{
    if (ids.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("rehacer_miniaturas") },
             { QStringLiteral("ids"), deLista(ids) } });
}

void Nucleo::vaciarPapelera()
{
    emit releaseTrashMedia({});
    mandar({ { QStringLiteral("cmd"), QStringLiteral("vaciar_papelera") } });
}

void Nucleo::deshacer()
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("deshacer") } });
}

void Nucleo::rehacer()
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("rehacer") } });
}

void Nucleo::pedirEtiquetas(const QString &prefijo)
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("etiquetas") },
             { QStringLiteral("prefijo"), prefijo } });
}

void Nucleo::pedirSugerencias(const QStringList &ids)
{
    m_sugerenciasPara = ids;
    if (ids.isEmpty()) {
        m_sugerencias.clear();
        emit sugerenciasCambio();
        return;
    }
    mandar({ { QStringLiteral("cmd"), QStringLiteral("sugerir_etiquetas") },
             { QStringLiteral("ids"), QJsonArray::fromStringList(ids) } });
}

void Nucleo::pedirFicha(const QString &id)
{
    if (id.isEmpty()) {
        m_ficha.clear();
        emit fichaCambio();
        return;
    }
    mandar({ { QStringLiteral("cmd"), QStringLiteral("ficha") },
             { QStringLiteral("id"), id } });
}

void Nucleo::importar(const QStringList &rutas, const QString &carpeta)
{
    if (rutas.isEmpty()) return;
    QJsonObject o { { QStringLiteral("cmd"), QStringLiteral("importar") },
                    { QStringLiteral("rutas"), deLista(rutas) } };
    if (!carpeta.isEmpty()) o[QStringLiteral("carpeta")] = carpeta;
    mandar(o);
}

void Nucleo::traerDeOtra(const QString &origen, const QStringList &ids, const QString &carpeta)
{
    if (ids.isEmpty()) return;
    QJsonObject o { { QStringLiteral("cmd"), QStringLiteral("traer_de_otra") },
                    { QStringLiteral("origen"), origen },
                    { QStringLiteral("ids"), deLista(ids) } };
    if (!carpeta.isEmpty()) o[QStringLiteral("carpeta")] = carpeta;
    mandar(o);
}

void Nucleo::importarDeFuera(const QStringList &rutas, const QString &carpeta,
                             const QString &origen, bool mover, const QString &etiqueta)
{
    if (rutas.isEmpty()) return;
    QJsonObject o { { QStringLiteral("cmd"), QStringLiteral("importar") },
                    { QStringLiteral("rutas"), deLista(rutas) },
                    { QStringLiteral("mover"), mover } };
    if (!carpeta.isEmpty()) o[QStringLiteral("carpeta")] = carpeta;
    if (!origen.isEmpty()) o[QStringLiteral("origen")] = origen;
    if (!etiqueta.isEmpty()) o[QStringLiteral("etiqueta")] = etiqueta;
    mandar(o);
}

void Nucleo::importarUrls(const QList<QUrl> &urls, const QString &carpeta)
{
    QStringList rutas;
    for (const QUrl &u : urls) {
        if (u.isLocalFile()) rutas.append(u.toLocalFile());
    }
    if (rutas.isEmpty()) {
        emit aviso(tr("eso no son archivos de este ordenador"), true);
        return;
    }
    importar(rutas, carpeta);
}

void Nucleo::abrirFuera(const QString &id)
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("abrir_fuera") },
             { QStringLiteral("id"), id } });
}


bool Nucleo::cuelgaDe(const QString &hija, const QString &padre) const
{
    if (hija.isEmpty() || padre.isEmpty()) return false;
    QHash<QString, QString> padres;
    for (const QVariant &v : m_carpetas) {
        const QVariantMap m = v.toMap();
        padres.insert(m.value(QStringLiteral("id")).toString(),
                      m.value(QStringLiteral("padre")).toString());
    }
    QString p = hija;
    // Tope de saltos: si el archivo trajera un ciclo, esto colgaría la ventana
    // en vez de contestar. Es el mismo seguro que lleva el recuento.
    for (int saltos = 0; !p.isEmpty() && saltos <= padres.size(); ++saltos) {
        if (p == padre) return true;
        p = padres.value(p);
    }
    return false;
}

void Nucleo::pedirTodasEtiquetas()
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("todas_etiquetas") } });
}

void Nucleo::renombrarEtiqueta(const QString &vieja, const QString &nueva)
{
    if (vieja.isEmpty() || nueva.trimmed().isEmpty() || vieja == nueva.trimmed()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("renombrar_etiqueta") },
             { QStringLiteral("vieja"), vieja },
             { QStringLiteral("nueva"), nueva.trimmed() } });
}

void Nucleo::borrarEtiqueta(const QString &nombre)
{
    if (nombre.isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("borrar_etiqueta") },
             { QStringLiteral("nombre"), nombre } });
}

void Nucleo::crearGrupo(const QString &nombre, const QString &color)
{
    if (nombre.trimmed().isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("crear_grupo") },
             { QStringLiteral("nombre"), nombre.trimmed() },
             { QStringLiteral("color"), color } });
}

void Nucleo::renombrarGrupo(const QString &id, const QString &nombre)
{
    if (id.isEmpty() || nombre.trimmed().isEmpty()) return;
    mandar({ { QStringLiteral("cmd"), QStringLiteral("renombrar_grupo") },
             { QStringLiteral("id"), id },
             { QStringLiteral("nombre"), nombre.trimmed() } });
}

void Nucleo::colorGrupo(const QString &id, const QString &color)
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("color_grupo") },
             { QStringLiteral("id"), id },
             { QStringLiteral("color"), color } });
}

void Nucleo::borrarGrupo(const QString &id)
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("borrar_grupo") },
             { QStringLiteral("id"), id } });
}

void Nucleo::agruparEtiqueta(const QString &etiqueta, const QString &grupo)
{
    QJsonObject o { { QStringLiteral("cmd"), QStringLiteral("agrupar_etiqueta") },
                    { QStringLiteral("etiqueta"), etiqueta } };
    if (!grupo.isEmpty()) o[QStringLiteral("grupo")] = grupo;
    mandar(o);
}

QString Nucleo::colorDeEtiqueta(const QString &etiqueta) const
{
    return m_colorEtiqueta.value(etiqueta);
}

void Nucleo::vigilar(const QString &ruta, const QString &carpeta, bool enlazar)
{
    if (ruta.isEmpty()) return;
    QJsonObject o { { QStringLiteral("cmd"), QStringLiteral("vigilar_carpeta") },
                    { QStringLiteral("ruta"), ruta } };
    if (!carpeta.isEmpty()) o[QStringLiteral("carpeta")] = carpeta;
    if (enlazar) o[QStringLiteral("enlazar")] = true;
    mandar(o);
}

void Nucleo::dejarDeVigilar(const QString &id)
{
    mandar({ { QStringLiteral("cmd"), QStringLiteral("dejar_de_vigilar") },
             { QStringLiteral("id"), id } });
}

QString Nucleo::vigiladaDe(const QString &carpeta) const
{
    for (const QVariant &v : m_vigiladas) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("carpeta")).toString() == carpeta)
            return m.value(QStringLiteral("ruta")).toString();
    }
    return {};
}

void Nucleo::reordenar(const QString &id, const QString &carpeta, const QString &antes,
                       const QString &despues)
{
    if (id.isEmpty() || (antes.isEmpty() && despues.isEmpty())) return;
    QJsonObject o { { QStringLiteral("cmd"), QStringLiteral("reordenar") },
                    { QStringLiteral("id"), id } };
    if (!carpeta.isEmpty()) o[QStringLiteral("carpeta")] = carpeta;
    if (!antes.isEmpty()) o[QStringLiteral("antes")] = antes;
    if (!despues.isEmpty()) o[QStringLiteral("despues")] = despues;
    mandar(o);
}
