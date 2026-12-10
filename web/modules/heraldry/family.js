// DovahHeraldry: the Family view (DHR-49), the Herald tab's third view beside the heraldic arms and the banner. The
// family is DovahHub's (its Family tab); the DLL answers "family" with the couple's arms impaled and each spouse and
// child with their arms: a child's are the player's with their mark of birth order, until they're given their own.
// Under them, the gallery (DHR-23): everyone else's arms in this save. Every word goes through t() and the catalogue.
(function (root) {
  'use strict';

  function create(mod, opts) {
    const t = opts.t;
    const $ = (name) => mod.root.querySelector(`[data-dher="${name}"]`);

    function button(label, data, key) {
      const b = document.createElement('button');
      b.type = 'button';
      b.className = 'dv-chip';
      b.setAttribute(data, key);
      b.setAttribute('data-meridian-id', 'dher-fam-' + data.slice(9) + '-' + key.replace(/[^A-Za-z0-9]/g, '-'));
      const span = document.createElement('span');
      span.textContent = t(label);
      b.appendChild(span);
      return b;
    }

    // the reply to "family": draws the couple and a card for each member; false when there's nothing to show, not even
    // a pointer to DovahHub's Family page
    function show(reply) {
      const members = reply && Array.isArray(reply.members) ? reply.members : [];
      $('fam-couple').hidden = !reply || !reply.impaled;
      $('fam-impaled').innerHTML = reply && reply.impaled ? reply.impaled : '';
      $('fam-impaled-blazon').textContent = reply && reply.impaledBlazon ? reply.impaledBlazon : '';
      const host = $('fam-members');
      host.innerHTML = '';
      for (const m of members) {
        const card = document.createElement('article');
        card.className = 'dher-fam__card';
        const shield = document.createElement('div');
        shield.className = 'dher-fam__shield';
        shield.innerHTML = m.svg || '';
        card.appendChild(shield);
        const name = document.createElement('p');
        name.className = 'dher-fam__name';
        name.textContent = m.name || t('Child');  // a name as DovahHub has it
        card.appendChild(name);
        const role = document.createElement('p');
        role.className = 'hearth-detail-note';
        // "Child 2 · crescent": the mark is a heraldic term, English as the blazon is
        role.textContent = m.role === 'spouse' ? t('Spouse') : `${t('Child')} ${m.order}${m.mark ? ' · ' + m.mark : ''}`;
        card.appendChild(role);
        if (m.editable) card.appendChild(button('Edit their arms', 'data-dher-fam-edit', m.key));
        if (m.own && m.role === 'child') card.appendChild(button('Use the family arms', 'data-dher-fam-reset', m.key));
        host.appendChild(card);
      }
      // DHR-23: on DovahHub's own Family page instead, when it shows them; DHR-53: the gallery too
      const onHub = !!(reply && reply.onHub);
      const galleryOnHub = !!(reply && reply.galleryOnHub);
      $('fam-onhub').hidden = !onHub || galleryOnHub;
      $('fam-galonhub').hidden = !galleryOnHub || onHub;
      $('fam-allonhub').hidden = !(onHub && galleryOnHub);
      $('fam-empty').hidden = members.length > 0 || onHub;
      // DHR-23: the gallery, everyone else's arms in this save: me, the followers with me, anyone given arms
      const gallery = reply && Array.isArray(reply.gallery) ? reply.gallery : [];
      const wall = $('fam-gallery');
      wall.innerHTML = '';
      for (const g of gallery) {
        const card = document.createElement('article');
        card.className = 'dher-fam__card';
        const shield = document.createElement('div');
        shield.className = 'dher-fam__shield';
        shield.innerHTML = g.svg || '';
        card.appendChild(shield);
        const name = document.createElement('p');
        name.className = 'dher-fam__name';
        name.textContent = g.role === 'me' ? t('You') : g.name;  // a name as the game has it
        card.appendChild(name);
        const role = document.createElement('p');
        role.className = 'hearth-detail-note';
        role.textContent = g.role === 'me' ? t('My own arms') : g.role === 'follower' ? t('With me now') : t('Given arms in this save');
        card.appendChild(role);
        if (g.role !== 'me') card.appendChild(button('Edit their arms', 'data-dher-fam-edit', g.key));
        wall.appendChild(card);
      }
      // only worth showing with someone besides me in it
      $('fam-gallery-box').hidden = gallery.length < 2;
      // offered while it has someone to show, or a pointer to where they went (DHR-23, DHR-53)
      return members.length > 0 || gallery.length > 1 || onHub || galleryOnHub;
    }

    mod.root.addEventListener('click', async (event) => {
      const edit = event.target.closest('[data-dher-fam-edit]');
      if (edit) { await opts.onEdit(edit.getAttribute('data-dher-fam-edit')); return; }
      const reset = event.target.closest('[data-dher-fam-reset]');
      if (reset) await opts.onReset(reset.getAttribute('data-dher-fam-reset'));
    });

    return { show };
  }

  root.DovahHeraldryFamily = { create };
})(typeof globalThis !== 'undefined' ? globalThis : this);
