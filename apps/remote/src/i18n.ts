// Textes de l'interface. Le français est la langue de référence ; l'anglais
// est prévu : il suffira d'ajouter un second dictionnaire de même forme.

const fr = {
  'app.title': 'Lyne Remote',
  'status.connecting': 'Connexion au poste de régie…',
  'status.offline': 'Liaison perdue — nouvel essai en cours…',
  'chip.connecting': 'Connexion…',
  'chip.offline': 'Hors ligne',
  'status.ready': 'Connecté',
  'status.unpaired': 'Non jumelé',
  'status.incompatible': 'Version incompatible',
  'status.unsupported': 'Indisponible',
  'chip.secure': 'chiffrée',
  'role.operator': 'Régisseur',
  'role.assistant': 'Assistant',
  'role.viewer': 'Lecture seule',

  'pair.title': 'Jumeler cet appareil',
  'pair.intro': 'Le plus simple : scannez le QR code affiché sur le poste de régie (bouton « Télécommande »). À défaut, saisissez ici le code de secours à six chiffres.',
  'pair.code': 'Code de secours',
  'pair.name': 'Nom de cet appareil',
  'pair.nameHint': 'Affiché sur le poste de régie pour vous reconnaître.',
  'pair.submit': 'Jumeler',
  'pair.needCode': 'Saisissez les six chiffres du code.',
  'pair.needName': 'Donnez un nom à cet appareil.',
  'pair.sending': 'Demande en cours…',
  'pair.waiting.title': 'Approuvez sur le poste de régie',
  'pair.waiting.text': 'La demande de « {name} » est affichée sur le poste. Rien n’est permis tant que l’opérateur ne l’a pas approuvée.',
  'pair.cancel': 'Annuler la demande',
  'pair.key': 'Cet appareil crée sa propre clé : elle ne le quitte jamais, et le poste peut lui retirer l’accès à tout moment.',

  'notice.pairing_failed': 'Code ou QR code incorrect ou expiré. Reprenez celui qu’affiche le poste.',
  'notice.rate_limited': 'Trop d’essais depuis cet appareil : nouvel essai dans une minute.',
  'notice.invalid_key': 'Le poste n’a pas pu vérifier la clé de cet appareil. Réessayez.',
  'notice.pairing_refused': 'Le poste de régie a refusé cet appareil.',
  'notice.pairing_expired': 'Personne n’a approuvé la demande sur le poste de régie.',
  'notice.session_ended': 'Le poste ne connaît plus cet appareil. Jumelez-le de nouveau.',
  'notice.revoked': 'Le poste de régie a retiré l’accès de cet appareil.',
  'notice.key_revoked': 'L’accès de cet appareil avait été retiré : une nouvelle clé vient d’être préparée, reprenez le jumelage.',
  'notice.clock_skew': 'L’heure de cet appareil est trop décalée : activez la date et l’heure automatiques, puis rechargez la page.',
  'notice.other_station': 'Un autre poste de régie répond à cette adresse : cet appareil n’y est pas jumelé.',
  'notice.incompatible': 'Ce poste de régie utilise une autre version du protocole ({detail}). Rechargez cette page depuis le poste, ou mettez à jour Lyne Studio.',
  'notice.unsupported': 'Cette page n’est pas ouverte sur une liaison sécurisée : le navigateur refuse de créer la clé de cet appareil. Ouvrez l’adresse en https fournie par le poste de régie. Lyne ne propose pas de mode non chiffré sur le réseau.',
  'notice.dismiss': 'Fermer',

  'live.noService': 'Aucun service ouvert sur le poste de régie.',
  'live.onAir': 'EN DIRECT',
  'live.program': 'AU PROGRAMME',
  'live.offAir': 'EN ATTENTE',
  'live.room.closed': 'Sortie fermée sur le poste : la salle ne voit rien.',
  'live.room.opening': 'Ouverture de la sortie : pas encore d’image confirmée.',
  'live.room.lost': 'Écran de la salle déconnecté : la salle ne voit rien.',
  'live.room.showing': 'La sortie de la salle affiche.',
  'live.room.unknown': 'Le poste n’a pas confirmé que la salle voit cette diapositive.',
  'live.rehearsal': 'RÉPÉTITION',
  'live.current': 'Au programme',
  'live.nothing': 'Rien au programme',
  'live.next': 'Ensuite',
  'live.end': 'Fin du déroulé',
  'live.flag.black': 'Noir actif',
  'live.flag.safety': 'Image de sécurité active',
  'live.flag.textCleared': 'Texte effacé',
  'live.flag.mediaCleared': 'Média effacé',

  'cmd.show.previous': 'Précédent',
  'cmd.show.next': 'Suivant',
  'cmd.show.goto': 'Aller à',
  'cmd.show.start': 'Démarrer le service',
  'cmd.output.black': 'Noir',
  'cmd.output.safety': 'Sécurité',
  'cmd.output.clear_text': 'Effacer texte',
  'cmd.output.clear_media': 'Effacer média',
  'cmd.output.clear_all': 'Effacer tout',
  'cmd.media.play': 'Lecture',
  'cmd.media.pause': 'Pause',
  'cmd.media.stop': 'Arrêt',
  'cmd.state.get': 'Actualiser',

  'why.offline': 'Liaison perdue : les commandes reprendront à la reconnexion.',
  'why.atEnd': 'Dernière diapositive déjà au programme.',
  'why.atStart': 'Première diapositive déjà au programme.',
  'why.busy': 'Commande en attente de confirmation…',
  'why.noMedia': 'Aucun média au programme.',
  'why.limited': 'Seules les commandes accordées à cet appareil par le poste de régie sont affichées.',
  'why.viewer': 'Lecture seule : cet appareil affiche le direct sans le commander.',

  'outputs.title': 'Sorties',
  'media.title': 'Média au programme',
  'media.state.playing': 'en lecture',
  'media.state.paused': 'en pause',
  'media.state.stopped': 'arrêté',

  'rundown.title': 'Déroulé',
  'rundown.empty': 'Le déroulé est vide.',
  'rundown.hidden': 'masqué',
  'rundown.slides': '{count} diapo.',
  'rundown.live': 'en direct',
  'rundown.program': 'au programme',
  'rundown.confirm': 'Envoyer « {title} » au programme ?',
  'rundown.send': 'Envoyer',
  'rundown.cancel': 'Annuler',

  'kind.section': 'Partie',
  'kind.song': 'Chant',
  'kind.bible': 'Bible',
  'kind.announcement': 'Annonce',
  'kind.media': 'Média',
  'kind.countdown': 'Compte à rebours',
  'kind.free': 'Libre',

  'fail.offline': 'non envoyée : liaison perdue.',
  'fail.timeout': 'non confirmée : pas de réponse du poste. Vérifiez le direct avant de recommencer.',
  'fail.connection_lost': 'non confirmée : liaison coupée avant la réponse. Vérifiez le direct.',
  'fail.revoked': 'non appliquée : l’accès de cet appareil a été retiré.',
  'fail.rejected': 'refusée par le poste',
  'fail.failed': 'échouée sur le poste',
  'fail.expired': 'trop ancienne : le poste ne l’a pas appliquée',

  'device.forget': 'Oublier cet appareil',
  'device.forget.confirm': 'La clé de cet appareil sera détruite et il devra être jumelé de nouveau. Sur le poste, pensez à lui retirer l’accès. Continuer ?',
  'device.forget.yes': 'Oui, oublier',
  'device.forget.no': 'Non',
  'device.phone': 'Téléphone',
  'device.tablet': 'Tablette',
  'device.computer': 'Ordinateur',

  'footer.secure': 'Liaison chiffrée avec le poste de régie.',
  'footer.local': 'Liaison limitée à ce poste (essais) : rien ne circule sur le réseau.',
} as const;

export type MessageKey = keyof typeof fr;

export function t(key: MessageKey, params: Record<string, string | number> = {}): string {
  let message: string = fr[key];
  for (const [name, value] of Object.entries(params)) message = message.replaceAll(`{${name}}`, String(value));
  return message;
}

export function hasMessage(key: string): key is MessageKey {
  return Object.hasOwn(fr, key);
}
