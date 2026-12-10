import { useEffect, useState } from 'react';

import type { CommandOutcome, ConnectionSnapshot, RemoteConnection } from '../connection.ts';
import { hasMessage, t, type MessageKey } from '../i18n.ts';
import { roleAllows, type CommandArgs, type CommandName, type LiveState } from '../protocol.ts';

interface ControlScreenProps {
  snapshot: ConnectionSnapshot;
  connection: RemoteConnection;
}

// Pilotage du direct. Tout ce qui est affiché vient du poste de régie : un
// bouton ne change d'aspect qu'à réception du nouvel état, jamais par avance.
export function ControlScreen({ snapshot, connection }: ControlScreenProps) {
  const state = snapshot.state;
  const [chosenItem, setChosenItem] = useState<number | null>(null);
  const [confirmForget, setConfirmForget] = useState(false);

  // Le déroulé a pu changer sur le poste : un choix en attente ne vaut plus.
  const rundownKey = state === null ? '' : state.rundown.map((entry) => `${entry.kind}:${entry.title}`).join('|');
  useEffect(() => setChosenItem(null), [rundownKey]);

  // Un échec reste affiché le temps d'être lu, puis s'efface.
  const failure = snapshot.lastOutcome !== null && !snapshot.lastOutcome.ok ? snapshot.lastOutcome : null;
  useEffect(() => {
    if (failure === null) return;
    const timer = window.setTimeout(() => connection.dismissOutcome(), 8000);
    return () => window.clearTimeout(timer);
  }, [failure, connection]);

  if (state === null) return null;

  const online = snapshot.phase === 'ready';
  const role = snapshot.role;
  const can = (command: CommandName) => roleAllows(role, command);
  const send = (command: CommandName, args?: CommandArgs) => void connection.send(command, args);

  // Raison pour laquelle une commande est indisponible, ou chaîne vide.
  const blocked = (command: CommandName, extra = ''): string => {
    if (!online) return t('why.offline');
    if (snapshot.pending.includes(command)) return t('why.busy');
    return extra;
  };

  const button = (
    command: CommandName,
    options: { args?: CommandArgs; active?: boolean; className?: string; reason?: string; label?: string } = {},
  ) => {
    const reason = blocked(command, options.reason ?? '');
    return (
      <button
        type="button"
        className={`button ${options.className ?? ''} ${options.active === true ? 'button-active' : ''}`}
        disabled={reason !== ''}
        title={reason}
        aria-pressed={options.active}
        data-command={command}
        onClick={() => send(command, options.args)}
      >
        {options.label ?? t(`cmd.${command}`)}
      </button>
    );
  };

  const flags: MessageKey[] = [];
  if (state.black) flags.push('live.flag.black');
  if (state.safety) flags.push('live.flag.safety');
  if (state.textCleared) flags.push('live.flag.textCleared');
  if (state.mediaCleared) flags.push('live.flag.mediaCleared');

  const nextReason = state.hasNext ? '' : t('why.atEnd');
  const previousReason = state.hasPrevious ? '' : t('why.atStart');
  const chosen = chosenItem !== null ? state.rundown[chosenItem] : undefined;

  return (
    <>
      {!online && (
        <div className="banner banner-error" role="alert">
          {t('why.offline')}
        </div>
      )}

      {failure !== null && (
        <div className="banner banner-error" role="alert" data-testid="failure">
          <span>
            <strong>{t(`cmd.${failure.name}`)}</strong> — {failureText(failure)}
          </span>
          <button type="button" className="link" onClick={() => connection.dismissOutcome()}>
            {t('notice.dismiss')}
          </button>
        </div>
      )}

      {/* --- Ce qui est à l'antenne ------------------------------------------------ */}
      <section className={`card live-card ${online ? '' : 'stale'}`} aria-live="polite">
        {state.serviceOpen ? (
          <>
            <div className="live-head">
              <span className="service-name">{state.serviceName}</span>
              <span className={`badge ${state.rehearsal ? 'badge-warn' : state.onAir ? 'badge-live' : 'badge-dim'}`}>
                {t(state.rehearsal ? 'live.rehearsal' : state.onAir ? 'live.onAir' : 'live.offAir')}
              </span>
            </div>
            <p className="label">{t('live.current')}</p>
            {state.itemIndex >= 0 ? (
              <>
                <p className="current-title" data-testid="current">
                  {state.itemTitle}
                  {state.slideLabel !== '' && state.slideLabel !== state.itemTitle && (
                    <span className="current-slide"> · {state.slideLabel}</span>
                  )}
                </p>
                {state.slideText !== '' && <p className="current-text">{state.slideText}</p>}
              </>
            ) : (
              <p className="current-title dim" data-testid="current">
                {t('live.nothing')}
              </p>
            )}
            <p className="next-line">
              <span className="label">{t('live.next')}</span> {state.hasNext ? state.nextLabel : t('live.end')}
            </p>
            {flags.length > 0 && (
              <ul className="flags">
                {flags.map((key) => (
                  <li key={key}>{t(key)}</li>
                ))}
              </ul>
            )}
          </>
        ) : (
          <p className="current-title dim">{t('live.noService')}</p>
        )}
      </section>

      {role === 'viewer' && <p className="hint role-note">{t('why.role.viewer')}</p>}

      {/* --- Avancer et reculer ---------------------------------------------------------- */}
      {state.serviceOpen && can('slide.next') && (
        <section className="move-row">
          {button('slide.previous', { className: 'button-large', reason: previousReason })}
          {button('slide.next', { className: 'button-large button-primary', reason: nextReason })}
        </section>
      )}
      {state.serviceOpen && can('slide.next') && (nextReason !== '' || previousReason !== '') && online && (
        <p className="hint">{[previousReason, nextReason].filter((reason) => reason !== '').join(' ')}</p>
      )}

      {role === 'assistant' && <p className="hint role-note">{t('why.role.assistant')}</p>}

      {state.serviceOpen && !state.onAir && !state.rehearsal && can('service.start') && (
        <section className="single-row">{button('service.start', { className: 'button-wide' })}</section>
      )}

      {/* --- Sorties : les boutons reflètent l'état confirmé par le poste -------------------- */}
      {can('output.black') && (
        <section className="card">
          <h2>{t('outputs.title')}</h2>
          <div className="grid">
            {button('output.black', { active: state.black, args: { on: !state.black } })}
            {button('output.safety', { active: state.safety, args: { on: !state.safety } })}
            {button('output.clearText', { active: state.textCleared, args: { on: !state.textCleared } })}
            {button('output.clearMedia', { active: state.mediaCleared, args: { on: !state.mediaCleared } })}
            {button('output.clearAll', { className: 'button-danger' })}
          </div>
        </section>
      )}

      {/* --- Média à l'antenne ----------------------------------------------------------------- */}
      {can('media.play') && state.media.loaded && (
        <section className="card">
          <h2>{t('media.title')}</h2>
          <p className="media-name">
            {state.media.name} — {mediaStateText(state)}
          </p>
          <div className="grid">
            {state.media.state === 'playing' ? button('media.pause') : button('media.play')}
            {button('media.stop')}
          </div>
        </section>
      )}

      {/* --- Déroulé : choisir, puis confirmer l'envoi à l'antenne ------------------------------- */}
      {state.serviceOpen && (
        <section className="card">
          <h2>{t('rundown.title')}</h2>
          {state.rundown.length === 0 && <p className="dim">{t('rundown.empty')}</p>}
          <ol className="rundown">
            {state.rundown.map((entry, index) => {
              const live = index === state.itemIndex;
              const selectable = can('slide.goto') && online && !entry.hidden && entry.slideCount > 0 && !live;
              const kindKey = `kind.${entry.kind}`;
              return (
                <li key={index} className={`${entry.kind === 'section' ? 'rundown-section' : ''} ${live ? 'rundown-live' : ''}`}>
                  <button
                    type="button"
                    className={`rundown-entry ${chosenItem === index ? 'rundown-chosen' : ''}`}
                    disabled={!selectable}
                    onClick={() => setChosenItem(chosenItem === index ? null : index)}
                  >
                    <span className="rundown-kind">{hasMessage(kindKey) ? t(kindKey) : entry.kind}</span>
                    <span className="rundown-title">{entry.title}</span>
                    <span className="rundown-meta">
                      {live
                        ? t('rundown.live')
                        : entry.hidden
                          ? t('rundown.hidden')
                          : entry.slideCount > 0
                            ? t('rundown.slides', { count: entry.slideCount })
                            : ''}
                    </span>
                  </button>
                </li>
              );
            })}
          </ol>

          {chosen !== undefined && chosenItem !== null && (
            <div className="confirm" role="group">
              <span>{t('rundown.confirm', { title: chosen.title })}</span>
              <div className="confirm-actions">
                <button
                  type="button"
                  className="button button-primary"
                  disabled={blocked('slide.goto') !== ''}
                  title={blocked('slide.goto')}
                  onClick={() => {
                    send('slide.goto', { item: chosenItem, slide: 0 });
                    setChosenItem(null);
                  }}
                >
                  {t('rundown.send')}
                </button>
                <button type="button" className="button" onClick={() => setChosenItem(null)}>
                  {t('rundown.cancel')}
                </button>
              </div>
            </div>
          )}
        </section>
      )}

      {/* --- Cet appareil ------------------------------------------------------------------------- */}
      <section className="device-row">
        {confirmForget ? (
          <div className="confirm" role="group">
            <span>{t('device.forget.confirm')}</span>
            <div className="confirm-actions">
              <button type="button" className="button button-danger" onClick={() => connection.forget()}>
                {t('device.forget.yes')}
              </button>
              <button type="button" className="button" onClick={() => setConfirmForget(false)}>
                {t('device.forget.no')}
              </button>
            </div>
          </div>
        ) : (
          <button type="button" className="link" onClick={() => setConfirmForget(true)}>
            {t('device.forget')}
          </button>
        )}
      </section>
    </>
  );
}

function failureText(outcome: CommandOutcome): string {
  const key = `fail.${outcome.code}`;
  if (hasMessage(key)) return t(key);
  // Refus du poste : son propre motif, sinon le code brut.
  return `${t('fail.refused')} : ${outcome.message !== '' ? outcome.message : outcome.code}.`;
}

function mediaStateText(state: LiveState): string {
  const key = `media.state.${state.media.state}`;
  return hasMessage(key) ? t(key) : state.media.state;
}
