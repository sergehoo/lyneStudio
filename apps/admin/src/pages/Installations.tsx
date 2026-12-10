import type { AdminApi } from '../api.ts';
import { formatDateTime, shortFingerprint } from '../format.ts';
import { useAction, useLoad } from '../hooks.ts';
import { can, whyNot } from '../permissions.ts';
import type { MembershipSummary } from '../types.ts';
import { ConfirmButton, Empty, LoadState, Notice } from '../ui.tsx';

export function InstallationsPage({ api, orgId, membership }: { api: AdminApi; orgId: string; membership: MembershipSummary }) {
  const installations = useLoad(() => api.installations(orgId), orgId);
  const action = useAction();
  const mayRevoke = can(membership, 'devices.revoke');

  return (
    <section>
      <header className="section-head">
        <h1>Postes Lyne Studio</h1>
        <button type="button" onClick={installations.reload}>Actualiser</button>
      </header>
      <p className="muted">
        Un poste s'inscrit depuis Lyne Studio (bouton « Lyne Admin »), avec un compte administrateur ou propriétaire. Il signe ensuite
        chaque échange avec sa propre clé, que ce serveur ne connaît que par sa partie publique. Comparez l'empreinte ci-dessous avec
        celle qu'affiche le poste.
      </p>
      <Notice text={action.message} failed={action.failed} />
      <LoadState state={installations}>
        {(list) => (list.length === 0 ? (
          <Empty>Aucun poste inscrit.</Empty>
        ) : (
          <table>
            <thead>
              <tr><th>Poste</th><th>Empreinte de la clé</th><th>Inscrit le</th><th>Dernière synchronisation</th><th>État</th><th>Action</th></tr>
            </thead>
            <tbody>
              {list.map((installation) => (
                <tr key={installation.id} className={installation.revoked ? 'dim' : undefined}>
                  <td>
                    <strong>{installation.name}</strong>
                    <div className="muted small">{[installation.platform, installation.app_version && `Lyne Studio ${installation.app_version}`].filter(Boolean).join(' · ')}</div>
                  </td>
                  <td><code>{shortFingerprint(installation.key_fingerprint)}…</code></td>
                  <td>{formatDateTime(installation.created_at)}</td>
                  <td>{installation.last_sync_at ? formatDateTime(installation.last_sync_at) : <span className="muted">jamais</span>}</td>
                  <td>
                    {installation.revoked
                      ? <span className="tag error">révoqué le {formatDateTime(installation.revoked_at)}</span>
                      : <span className="tag ok">autorisé</span>}
                  </td>
                  <td className="actions">
                    {installation.revoked ? null : (
                      <ConfirmButton label="Révoquer" confirmLabel="Révoquer ce poste"
                        message={`Révoquer « ${installation.name} » ? Il ne pourra plus se synchroniser, dès sa prochaine requête. Son direct n'est pas concerné, et il garde ses services. Pour le relier de nouveau, il faudra l'inscrire à nouveau.`}
                        disabled={!mayRevoke || action.busy} reason={whyNot(membership, 'de révoquer un poste')}
                        onConfirm={() => void action.run(async () => {
                          await api.revokeInstallation(orgId, installation.id);
                          installations.reload();
                          return `« ${installation.name} » est révoqué.`;
                        })} />
                    )}
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        ))}
      </LoadState>
    </section>
  );
}
