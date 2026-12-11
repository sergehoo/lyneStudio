#include "app/AirStatus.h"

#include "core/Journal.h"

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("direct");

QString knownOutputState(const QString &state)
{
    static const QStringList known { QStringLiteral("closed"), QStringLiteral("opening"), QStringLiteral("showing"),
                                     QStringLiteral("lost") };
    // Un état que l'on ne comprend pas n'est jamais pris pour une sortie qui affiche.
    return known.contains(state) ? state : QStringLiteral("closed");
}
} // namespace

AirStatus::AirStatus(Source source, QObject *parent)
    : QObject(parent)
    , m_source(std::move(source))
{
    m_view = evaluate(m_inputs);
}

AirView AirStatus::evaluate(const AirInputs &in)
{
    AirView view;
    const QString screen = in.roomScreen.isEmpty() ? tr("écran inconnu") : in.roomScreen;

    // --- La salle : ce que montre réellement la sortie Assemblée ---------------------------------------------
    view.room = knownOutputState(in.room);
    const bool showing = view.room == QLatin1String("showing");
    if (view.room == QLatin1String("lost")) {
        view.roomLabel = tr("écran déconnecté");
        view.roomTone = QStringLiteral("error");
        view.roomText = tr("Salle : écran « %1 » déconnecté — rien n'est projeté").arg(screen);
        view.roomHint = tr("L'écran de l'Assemblée est déconnecté : la salle ne voit rien. Le programme et le déroulé sont "
                           "conservés ; la sortie reprendra dès qu'il sera rebranché.");
    } else if (view.room == QLatin1String("opening")) {
        view.roomLabel = tr("ouverture…");
        view.roomTone = QStringLiteral("warn");
        view.roomText = tr("Salle : ouverture de la sortie sur « %1 » — pas encore d'image confirmée").arg(screen);
        view.roomHint = tr("La sortie est demandée sur « %1 », mais le moteur n'a pas encore confirmé qu'elle affiche : "
                           "tant que ce n'est pas fait, rien n'est annoncé « en direct ».").arg(screen);
    } else if (!showing) {
        view.roomLabel = tr("sortie fermée");
        view.roomTone = in.programLoaded ? QStringLiteral("warn") : QStringLiteral("dim");
        view.roomText = tr("Salle : sortie fermée — rien n'est projeté");
        view.roomHint = in.programLoaded
            ? tr("Une diapositive est au programme, mais la sortie de l'Assemblée est fermée : la salle ne voit rien. "
                 "Ouvrez la sortie dans « Écrans ».")
            : tr("La sortie de l'Assemblée est fermée : la salle ne voit rien. Choisissez son écran dans « Écrans ».");
    } else {
        if (in.black) {
            view.roomLabel = tr("noir");
            view.roomTone = QStringLiteral("live");
            view.roomText = tr("Salle : projection sur « %1 » — noir").arg(screen);
        } else if (in.safety) {
            view.roomLabel = tr("sécurité");
            view.roomTone = QStringLiteral("warn");
            view.roomFilled = true;
            view.roomText = tr("Salle : projection sur « %1 » — diapositive de sécurité").arg(screen);
        } else if (in.programLoaded) {
            view.roomLabel = tr("en direct");
            view.roomTone = QStringLiteral("live");
            view.roomFilled = true;
            view.roomText = tr("Salle : projection sur « %1 »").arg(screen);
        } else {
            view.roomLabel = tr("rien au programme");
            view.roomTone = QStringLiteral("ok");
            view.roomText = tr("Salle : sortie ouverte sur « %1 » — rien au programme").arg(screen);
        }
        view.roomHint = tr("%1. Cliquez pour régler les écrans.").arg(in.roomDetail.isEmpty() ? view.roomText : in.roomDetail);
    }

    // --- Le programme : ce que l'opérateur a envoyé, et s'il est réellement vu -------------------------------
    if (in.rehearsal) {
        view.program = QStringLiteral("rehearsal");
        view.programBadge = tr("RÉPÉTITION");
        view.programTone = QStringLiteral("preview");
        view.programNote = tr("les sorties publiques ne bougent pas");
        view.programCaption = tr("Répétition : les sorties publiques ne bougent pas. %1.").arg(view.roomText);
    } else if (!in.programLoaded) {
        view.program = QStringLiteral("none");
        view.programBadge = tr("EN ATTENTE");
        view.programTone = QStringLiteral("dim");
        view.programCaption = showing ? tr("Rien au programme : la sortie est ouverte sur « %1 » et montre du noir.").arg(screen)
                                      : tr("Rien au programme. %1.").arg(view.roomText);
    } else if (showing) {
        view.program = QStringLiteral("live");
        view.programBadge = tr("EN DIRECT");
        view.programTone = QStringLiteral("live");
        view.programCaption = view.roomText + QLatin1Char('.');
    } else {
        view.program = QStringLiteral("program");
        view.programBadge = tr("AU PROGRAMME");
        view.programTone = QStringLiteral("hold");
        if (view.room == QLatin1String("lost")) {
            view.programNote = tr("écran déconnecté");
            view.programCaption = tr("Écran « %1 » déconnecté : la salle ne voit rien. La sortie reprendra à son retour.").arg(screen);
        } else if (view.room == QLatin1String("opening")) {
            view.programNote = tr("ouverture de la sortie…");
            view.programCaption = tr("Ouverture de la sortie sur « %1 » : pas encore d'image confirmée.").arg(screen);
        } else {
            view.programNote = tr("sortie fermée");
            view.programCaption = tr("Sortie fermée : la salle ne voit rien. Ouvrez-la dans « Écrans ».");
        }
    }

    // --- Le retour scène ------------------------------------------------------------------------------------------
    view.stage = knownOutputState(in.stage);
    const QString stageScreen = in.stageScreen.isEmpty() ? tr("écran inconnu") : in.stageScreen;
    view.stageTone = QStringLiteral("dim");
    if (view.stage == QLatin1String("lost")) {
        view.stageText = tr("Retour scène : écran « %1 » déconnecté").arg(stageScreen);
        view.stageTone = QStringLiteral("error");
    } else if (view.stage == QLatin1String("opening")) {
        view.stageText = tr("Retour scène : ouverture sur « %1 »…").arg(stageScreen);
        view.stageTone = QStringLiteral("warn");
    } else if (view.stage == QLatin1String("showing")) {
        view.stageText = tr("Retour scène : sur « %1 »").arg(stageScreen);
    } else {
        view.stageText = tr("Retour scène : fermé");
    }

    // --- La diffusion en ligne : lue auprès de l'encodeur, jamais déduite de la projection --------------------
    const QString simulated = in.encoderLinked && in.simulator ? tr(" · simulateur") : QString();
    if (!in.encoderLinked) {
        view.stream = in.encoderFailed ? QStringLiteral("failed") : QStringLiteral("unlinked");
        view.streamLabel = in.encoderFailed ? tr("OBS injoignable") : tr("non relié");
        view.streamTone = in.encoderFailed ? QStringLiteral("error") : QStringLiteral("dim");
        view.streamHint = in.encoderFailed ? tr("La connexion à OBS a échoué : voir « Régie AV ».")
                                           : tr("Aucun encodeur n'est relié : Lyne Studio ne sait rien de la diffusion en ligne.");
    } else {
        if (!in.streamKnown) {
            view.stream = QStringLiteral("unknown");
            view.streamLabel = tr("état inconnu");
            view.streamTone = QStringLiteral("warn");
        } else if (in.streamActive) {
            view.stream = QStringLiteral("live");
            view.streamLabel = in.streamTimecode.isEmpty() ? tr("en diffusion")
                                                           : tr("en diffusion %1").arg(in.streamTimecode.section(QLatin1Char('.'), 0, 0));
            view.streamTone = QStringLiteral("stream");
            view.streamFilled = true;
        } else {
            view.stream = QStringLiteral("idle");
            view.streamLabel = tr("à l'arrêt");
            view.streamTone = QStringLiteral("ok");
        }
        view.streamLabel += simulated;
        view.streamHint = in.simulator ? tr("État lu auprès d'un SIMULATEUR d'OBS : aucune diffusion réelle n'a lieu.")
                                       : tr("État lu auprès d'OBS (%1).").arg(in.encoderName);
    }
    view.streamText = tr("Streaming : %1").arg(view.streamLabel);
    view.streamHint += QLatin1Char(' ')
                       + tr("Lyne Studio lit cet état ; il ne démarre ni n'arrête la diffusion. Sans rapport avec la projection en salle.");
    return view;
}

QJsonObject AirStatus::remoteState() const
{
    return {
        { QStringLiteral("program"), m_view.program },
        { QStringLiteral("room"), m_view.room },
        { QStringLiteral("room_screen"), m_inputs.roomScreen },
        { QStringLiteral("stream"), m_view.stream },
    };
}

void AirStatus::refresh()
{
    const AirInputs before = m_inputs;
    const AirView old = m_view;
    m_inputs = m_source ? m_source() : AirInputs {};
    m_view = evaluate(m_inputs);
    if (m_primed)
        announce(before, old);
    m_primed = true;
    if (m_view != old || m_inputs.roomScreen != before.roomScreen)
        emit changed();
}

// Le journal dit la même chose que les étiquettes : « En direct » seulement si la salle le voit.
void AirStatus::announce(const AirInputs &before, const AirView &old)
{
    if (!m_inputs.programLoaded || m_inputs.rehearsal)
        return;
    const QString title = m_inputs.programTitle;

    // Un nouvel envoi au programme.
    if (m_inputs.programSince != before.programSince || !before.programLoaded) {
        if (m_view.program == QLatin1String("live"))
            logInfo(kCategory, tr("En direct : %1").arg(title));
        else
            logInfo(kCategory, tr("Au programme (%1) : %2").arg(m_view.programNote, title));
        return;
    }

    // Le même programme, mais la salle vient de le perdre ou de le retrouver.
    if (old.program == QLatin1String("live") && m_view.program == QLatin1String("program")) {
        if (m_view.room == QLatin1String("closed")) {
            const QString message = tr("Sortie de l'Assemblée fermée : « %1 » reste au programme, la salle ne voit plus rien.").arg(title);
            logWarning(kCategory, message);
            emit notice(QStringLiteral("warning"), message);
        }
        // Écran déconnecté : la sortie l'a déjà écrit au journal et la régie l'affiche en bandeau.
    } else if (old.program == QLatin1String("program") && m_view.program == QLatin1String("live")) {
        const QString message = tr("Sortie de l'Assemblée confirmée sur « %1 » : « %2 » est en direct.").arg(m_inputs.roomScreen, title);
        logInfo(kCategory, message);
        emit notice(QStringLiteral("info"), message);
    }
}

} // namespace lyne
