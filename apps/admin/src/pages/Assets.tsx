import { useEffect, useRef, useState } from 'react';
import type { FormEvent } from 'react';

import type { AdminApi, UploadStage } from '../api.ts';
import { ASSET_KIND_LABELS, formatBytes, formatDateTime, RIGHTS_LABELS } from '../format.ts';
import { messageOf, useAction, useLoad } from '../hooks.ts';
import { can, whyNot } from '../permissions.ts';
import type { Asset, MembershipSummary, RightsStatus } from '../types.ts';
import { Empty, LoadState, Notice } from '../ui.tsx';

// Le fichier est lu en entier en mémoire pour calculer son empreinte : au-delà, mieux vaut un outil dédié.
const MAX_BROWSER_UPLOAD = 256 * 1024 * 1024;

const STAGE_LABELS: Record<UploadStage, string> = {
  hashing: 'Calcul de l\'empreinte…',
  announcing: 'Annonce au serveur…',
  sending: 'Envoi du contenu…',
  verifying: 'Vérification par le serveur…',
};

export function AssetsPage({ api, orgId, membership }: { api: AdminApi; orgId: string; membership: MembershipSummary }) {
  const [assets, setAssets] = useState<Asset[]>([]);
  const [next, setNext] = useState<string | null>(null);
  const [moreError, setMoreError] = useState('');
  const first = useLoad(() => api.assets(orgId), orgId);
  const upload = useAction();
  const [stage, setStage] = useState<UploadStage | null>(null);
  const [rights, setRights] = useState<RightsStatus>('owned');
  const [source, setSource] = useState('');
  const [license, setLicense] = useState('');
  const fileInput = useRef<HTMLInputElement>(null);
  const mayUpload = can(membership, 'assets.write');

  useEffect(() => {
    if (first.data) {
      setAssets(first.data.results);
      setNext(first.data.next);
    }
  }, [first.data]);

  const submit = (event: FormEvent) => {
    event.preventDefault();
    const file = fileInput.current?.files?.[0];
    void upload.run(async () => {
      if (!file) throw new Error('aucun fichier');
      try {
        const asset = await api.uploadAsset(orgId, file, { source: source.trim(), license: license.trim(), rights_status: rights }, setStage);
        if (fileInput.current) fileInput.current.value = '';
        first.reload();
        return `« ${asset.name} » est disponible (${formatBytes(asset.size)}). Le serveur a vérifié sa taille et son empreinte.`;
      } finally {
        setStage(null);
      }
    });
  };

  const [chosenSize, setChosenSize] = useState<number | null>(null);
  const tooLarge = chosenSize !== null && chosenSize > MAX_BROWSER_UPLOAD;

  return (
    <section>
      <header className="section-head">
        <h1>Médias</h1>
        <button type="button" onClick={first.reload}>Actualiser</button>
      </header>
      <p className="muted">
        Bibliothèque de médias de l'organisation. Les médias que cite un service y sont déposés par le poste qui le publie, puis repris par
        les autres postes. Un fichier ajouté depuis cette page n'est cité par aucun service : il est gardé ici, sans être distribué aux postes.
        N'y déposez que des contenus que l'organisation a le droit d'utiliser, et dites d'où ils viennent.
      </p>

      <form className="card stack" onSubmit={submit}>
        <h2>Ajouter un média</h2>
        <fieldset disabled={!mayUpload || upload.busy} title={mayUpload ? undefined : whyNot(membership, 'd\'ajouter des médias')}>
          <label>
            Fichier
            <input type="file" ref={fileInput} required onChange={(event) => setChosenSize(event.target.files?.[0]?.size ?? null)} />
          </label>
          <div className="grid">
            <label>
              Droits
              <select value={rights} onChange={(event) => setRights(event.target.value as RightsStatus)}>
                {(Object.keys(RIGHTS_LABELS) as RightsStatus[]).map((key) => <option key={key} value={key}>{RIGHTS_LABELS[key]}</option>)}
              </select>
            </label>
            <label>
              Source
              <input value={source} maxLength={300} placeholder="Auteur, éditeur, banque d'images…" onChange={(event) => setSource(event.target.value)} />
            </label>
            <label>
              Licence ou autorisation
              <input value={license} maxLength={300} placeholder="Facultatif" onChange={(event) => setLicense(event.target.value)} />
            </label>
          </div>
          <div>
            <button type="submit" className="primary" disabled={tooLarge}
              title={tooLarge ? 'Fichier trop volumineux pour un envoi depuis le navigateur' : undefined}>
              {upload.busy ? (stage ? STAGE_LABELS[stage] : 'Envoi…') : 'Téléverser'}
            </button>
          </div>
        </fieldset>
        {!mayUpload ? <p className="muted small">{whyNot(membership, 'd\'ajouter des médias')}</p> : null}
        {tooLarge ? (
          <Notice failed text={`Ce fichier pèse ${formatBytes(chosenSize ?? 0)}. Depuis le navigateur, la limite est de ${formatBytes(MAX_BROWSER_UPLOAD)} : le fichier y est lu en entier pour calculer son empreinte.`} />
        ) : null}
        <Notice text={upload.message === 'aucun fichier' ? 'Choisissez un fichier.' : upload.message} failed={upload.failed} />
      </form>

      <LoadState state={first}>
        {() => (assets.length === 0 ? (
          <Empty>Aucun média disponible.</Empty>
        ) : (
          <table>
            <thead>
              <tr><th>Nom</th><th>Type</th><th>Taille</th><th>Droits et source</th><th>Ajouté le</th></tr>
            </thead>
            <tbody>
              {assets.map((asset) => (
                <tr key={asset.id}>
                  <td>{asset.name}</td>
                  <td>{ASSET_KIND_LABELS[asset.kind] ?? asset.kind}<span className="muted small"> · {asset.mime}</span></td>
                  <td>{formatBytes(asset.size)}</td>
                  <td>
                    {RIGHTS_LABELS[asset.provenance.rights_status ?? 'unknown'] ?? 'Droits non précisés'}
                    {asset.provenance.source ? <span className="muted small"> · {asset.provenance.source}</span> : null}
                  </td>
                  <td>{formatDateTime(asset.created_at)}</td>
                </tr>
              ))}
            </tbody>
          </table>
        ))}
      </LoadState>
      {next ? (
        <p>
          <button type="button" onClick={() => {
            setMoreError('');
            api.assets(orgId, next).then((page) => {
              setAssets((current) => [...current, ...page.results]);
              setNext(page.next);
            }, (error: unknown) => setMoreError(messageOf(error)));
          }}>Afficher la suite</button>
        </p>
      ) : null}
      <Notice text={moreError} failed />
    </section>
  );
}
