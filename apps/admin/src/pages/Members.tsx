import { useState } from 'react';
import type { FormEvent } from 'react';

import type { AdminApi } from '../api.ts';
import { fieldErrors } from '../api.ts';
import { formatDateTime, MEMBER_STATUS_LABELS } from '../format.ts';
import { useAction, useLoad } from '../hooks.ts';
import { assignableRoles, can, canManageMember, ROLE_HELP, ROLE_LABELS, ROLES, whyNot } from '../permissions.ts';
import type { Member, MembershipSummary, Role } from '../types.ts';
import { ConfirmButton, LoadState, Notice } from '../ui.tsx';

export function MembersPage({ api, orgId, membership, ownEmail }: { api: AdminApi; orgId: string; membership: MembershipSummary; ownEmail: string }) {
  const members = useLoad(() => api.members(orgId), orgId);
  const action = useAction();
  const invite = useAction();
  const [email, setEmail] = useState('');
  const roles = assignableRoles(membership);
  const [role, setRole] = useState<Role>('viewer');
  const [details, setDetails] = useState<string[]>([]);
  const mayInvite = can(membership, 'members.invite');

  const submit = (event: FormEvent) => {
    event.preventDefault();
    setDetails([]);
    void invite.run(async () => {
      try {
        const invited = await api.invite(orgId, email, role);
        setEmail('');
        members.reload();
        return `Invitation enregistrée pour ${invited.email} (${ROLE_LABELS[invited.role]}). Aucun e-mail n'est envoyé : la personne la verra en se connectant.`;
      } catch (error) {
        setDetails(fieldErrors(error));
        throw error;
      }
    });
  };

  const change = (member: Member, changes: { role?: Role; status?: 'active' | 'suspended' }, done: string) =>
    void action.run(async () => {
      await api.updateMember(orgId, member.id, changes);
      members.reload();
      return done;
    });

  return (
    <section>
      <header className="section-head">
        <h1>Membres</h1>
        <button type="button" onClick={members.reload}>Actualiser</button>
      </header>

      <form className="card stack" onSubmit={submit}>
        <h2>Inviter une personne</h2>
        <fieldset disabled={!mayInvite || invite.busy} title={mayInvite ? undefined : whyNot(membership, 'd\'inviter des membres')}>
          <div className="grid">
            <label>
              Adresse e-mail
              <input type="email" value={email} required onChange={(event) => setEmail(event.target.value)} />
            </label>
            <label>
              Rôle
              <select value={role} onChange={(event) => setRole(event.target.value as Role)}>
                {(roles.length > 0 ? roles : (['viewer'] as Role[])).map((entry) => <option key={entry} value={entry}>{ROLE_LABELS[entry]}</option>)}
              </select>
            </label>
          </div>
          <p className="muted small">{ROLE_LABELS[role]} : {ROLE_HELP[role]}</p>
          <div><button type="submit" className="primary">{invite.busy ? 'Enregistrement…' : 'Inviter'}</button></div>
        </fieldset>
        {!mayInvite ? <p className="muted small">{whyNot(membership, 'd\'inviter des membres')}</p> : null}
        <Notice text={invite.message} failed={invite.failed} />
        {details.length > 0 ? <ul className="notice notice-error">{details.map((line) => <li key={line}>{line}</li>)}</ul> : null}
      </form>

      <Notice text={action.message} failed={action.failed} />
      <LoadState state={members}>
        {(list) => (
          <table>
            <thead>
              <tr><th>Membre</th><th>Rôle</th><th>État</th><th>Depuis</th><th>Actions</th></tr>
            </thead>
            <tbody>
              {list.map((member) => {
                const manageable = canManageMember(membership, member.role);
                const reason = member.role === 'owner' && can(membership, 'members.manage')
                  ? 'Seul un propriétaire peut modifier un propriétaire.'
                  : whyNot(membership, 'de gérer les membres');
                const self = member.email === ownEmail && member.status !== 'invited';
                return (
                  <tr key={member.id}>
                    <td>
                      {member.display_name ? <strong>{member.display_name} </strong> : null}
                      {member.email}{self ? <span className="tag">vous</span> : null}
                    </td>
                    <td>
                      <select value={member.role} disabled={!manageable || action.busy} title={manageable ? undefined : reason}
                        aria-label={`Rôle de ${member.email}`}
                        onChange={(event) => change(member, { role: event.target.value as Role },
                          `${member.email} est maintenant ${ROLE_LABELS[event.target.value as Role]}.`)}>
                        {/* Toujours dans le même ordre ; le rôle actuel reste affiché même s'il n'est pas attribuable par ce compte. */}
                        {ROLES.filter((entry) => entry === member.role || roles.includes(entry)).map((entry) => <option key={entry} value={entry}>{ROLE_LABELS[entry]}</option>)}
                      </select>
                    </td>
                    <td>{MEMBER_STATUS_LABELS[member.status]}</td>
                    <td>{formatDateTime(member.joined_at ?? member.invited_at)}</td>
                    <td className="actions">
                      {member.status === 'active' ? (
                        <button type="button" disabled={!manageable || action.busy} title={manageable ? undefined : reason}
                          onClick={() => change(member, { status: 'suspended' }, `${member.email} est suspendu : son accès est coupé, son appartenance est gardée.`)}>
                          Suspendre
                        </button>
                      ) : null}
                      {member.status === 'suspended' ? (
                        <button type="button" disabled={!manageable || action.busy} title={manageable ? undefined : reason}
                          onClick={() => change(member, { status: 'active' }, `${member.email} est de nouveau actif.`)}>
                          Réactiver
                        </button>
                      ) : null}
                      <ConfirmButton
                        label={member.status === 'invited' ? 'Annuler l\'invitation' : 'Retirer'}
                        confirmLabel={member.status === 'invited' ? 'Annuler l\'invitation' : 'Retirer'}
                        message={member.status === 'invited'
                          ? `Annuler l'invitation de ${member.email} ?`
                          : `Retirer ${member.email} de l'organisation ? Son compte n'est pas supprimé, mais il n'aura plus aucun accès ici.`}
                        disabled={!manageable || action.busy} reason={reason}
                        onConfirm={() => void action.run(async () => {
                          await api.removeMember(orgId, member.id);
                          members.reload();
                          return member.status === 'invited' ? `Invitation de ${member.email} annulée.` : `${member.email} ne fait plus partie de l'organisation.`;
                        })} />
                    </td>
                  </tr>
                );
              })}
            </tbody>
          </table>
        )}
      </LoadState>
      <p className="muted small">Une organisation garde toujours au moins un propriétaire actif : le serveur refuse de retirer ou de rétrograder le dernier.</p>
    </section>
  );
}
