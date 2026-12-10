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
  'role.operator': 'Régisseur',
  'role.assistant': 'Assistant',
  'role.viewer': 'Lecture seule',

  'pair.title': 'Jumeler cet appareil',
  'pair.intro': 'Sur le poste de régie, ouvrez « Télécommande » et saisissez ici le code à six chiffres affiché.',
  'pair.code': 'Code de jumelage',
  'pair.name': 'Nom de cet appareil',
  'pair.nameHint': 'Affiché sur le poste de régie pour vous reconnaître.',
  'pair.submit': 'Jumeler',
  'pair.needCode': 'Saisissez les six chiffres du code.',
  'pair.needName': 'Donnez un nom à cet appareil.',
  'pair.sending': 'Envoi du code…',
  'pair.waiting.title': 'Confirmez sur le poste de régie',
  'pair.waiting.text': 'La demande de « {name} » est affichée sur le poste. L’opérateur doit l’accepter et choisir votre rôle.',
  'pair.cancel': 'Annuler la demande',

  'notice.pairing_failed': 'Code incorrect ou expiré. Reprenez le code affiché sur le poste.',
  'notice.pairing_locked': 'Trop d’essais refusés : le jumelage est suspendu un instant.',
  'notice.pairing_refused': 'Le poste de régie a refusé cet appareil.',
  'notice.pairing_expired': 'Personne n’a confirmé la demande sur le poste de régie.',
  'notice.session_ended': 'La session de cet appareil n’est plus valable (régie redémarrée ou session retirée). Jumelez-le de nouveau.',
  'notice.revoked': 'Le poste de régie a retiré l’accès de cet appareil.',
  'notice.incompatible': 'Ce poste de régie utilise une autre version du protocole ({detail}). Mettez à jour Lyne Studio ou rechargez cette page depuis le poste.',
  'notice.dismiss': 'Fermer',

  'live.noService': 'Aucun service ouvert sur le poste de régie.',
  'live.onAir': 'EN DIRECT',
  'live.offAir': 'HORS ANTENNE',
  'live.rehearsal': 'RÉPÉTITION',
  'live.current': 'À l’antenne',
  'live.nothing': 'Rien à l’antenne',
  'live.next': 'Ensuite',
  'live.end': 'Fin du déroulé',
  'live.flag.black': 'Noir actif',
  'live.flag.safety': 'Image de sécurité active',
  'live.flag.textCleared': 'Texte effacé',
  'live.flag.mediaCleared': 'Média effacé',

  'cmd.slide.previous': 'Précédent',
  'cmd.slide.next': 'Suivant',
  'cmd.slide.goto': 'Aller à',
  'cmd.service.start': 'Démarrer le service',
  'cmd.output.black': 'Noir',
  'cmd.output.safety': 'Sécurité',
  'cmd.output.clearText': 'Effacer texte',
  'cmd.output.clearMedia': 'Effacer média',
  'cmd.output.clearAll': 'Effacer tout',
  'cmd.media.play': 'Lecture',
  'cmd.media.pause': 'Pause',
  'cmd.media.stop': 'Arrêt',
  'cmd.state.get': 'Actualiser',

  'why.offline': 'Liaison perdue : les commandes reprendront à la reconnexion.',
  'why.atEnd': 'Dernière diapositive déjà à l’antenne.',
  'why.atStart': 'Première diapositive déjà à l’antenne.',
  'why.busy': 'Commande en attente de confirmation…',
  'why.noMedia': 'Aucun média à l’antenne.',
  'why.role.assistant': 'Rôle Assistant : seules les commandes Précédent et Suivant sont permises à cet appareil.',
  'why.role.viewer': 'Lecture seule : cet appareil affiche le direct sans le commander.',

  'outputs.title': 'Sorties',
  'media.title': 'Média à l’antenne',
  'media.state.playing': 'en lecture',
  'media.state.paused': 'en pause',
  'media.state.stopped': 'arrêté',

  'rundown.title': 'Déroulé',
  'rundown.empty': 'Le déroulé est vide.',
  'rundown.hidden': 'masqué',
  'rundown.slides': '{count} diapo.',
  'rundown.live': 'à l’antenne',
  'rundown.confirm': 'Envoyer « {title} » à l’antenne ?',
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
  'fail.timeout': 'non confirmée : pas de réponse du poste. Vérifiez le direct.',
  'fail.connection_lost': 'non confirmée : liaison coupée avant la réponse. Vérifiez le direct.',
  'fail.refused': 'refusée par le poste',

  'device.forget': 'Oublier cet appareil',
  'device.forget.confirm': 'Cet appareil devra être jumelé de nouveau. Continuer ?',
  'device.forget.yes': 'Oui, oublier',
  'device.forget.no': 'Non',
  'device.phone': 'Téléphone',
  'device.tablet': 'Tablette',
  'device.computer': 'Ordinateur',

  'footer.lan': 'Liaison locale non chiffrée : à utiliser sur le réseau de la régie uniquement.',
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
