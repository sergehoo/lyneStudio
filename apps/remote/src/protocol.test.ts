import assert from 'node:assert/strict';
import { test } from 'node:test';

import { parseLiveState } from './protocol.ts';

const base = {
  service_open: true,
  service_name: 'Culte',
  service_status: 'live',
  on_air: true,
  rehearsal: false,
  item_index: 0,
  slide_index: 0,
  rundown: [],
  media: { loaded: false, state: 'stopped', name: '' },
};

test('« en direct » seulement quand le poste le confirme', () => {
  const live = parseLiveState({ ...base, program_state: 'live', room: 'showing', room_screen: 'Projecteur' });
  assert.equal(live?.programState, 'live');
  assert.equal(live?.room, 'showing');
  assert.equal(live?.roomScreen, 'Projecteur');
});

test('au programme, sortie fermée ou écran perdu : jamais « en direct »', () => {
  for (const room of ['closed', 'opening', 'lost']) {
    const state = parseLiveState({ ...base, program_state: 'program', room });
    assert.equal(state?.programState, 'program');
    assert.equal(state?.room, room);
    assert.equal(state?.onAir, true);
  }
});

test('un poste qui ne dit rien de la sortie ne fait pas croire au direct', () => {
  // Ancien poste : seulement « on_air ».
  const old = parseLiveState(base);
  assert.equal(old?.programState, 'program');
  assert.equal(old?.room, 'unknown');
  // Valeurs inconnues : même prudence.
  const odd = parseLiveState({ ...base, program_state: 'broadcasting', room: 'open' });
  assert.equal(odd?.programState, 'program');
  assert.equal(odd?.room, 'unknown');
  assert.equal(parseLiveState({ ...base, on_air: false })?.programState, 'none');
  assert.equal(parseLiveState({ ...base, rehearsal: true })?.programState, 'rehearsal');
});
