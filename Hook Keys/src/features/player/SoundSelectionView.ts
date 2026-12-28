import type { FixedSoundDefinition, SoundCatalogCategory } from '../sound-library/SoundCatalog';
import type { SoundCategoryId } from '../sound-library/SoundCategories';
import { VOCODER_COLOR, VOCODER_NAME } from './Vocoder';

export const USER_SOUNDFONT_COLOR = '#7254bb';
// Folder buttons: Favorites in yellow and User in blue (the user's SF2 stay purple).
export const FAVORITES_COLOR = '#f2c230';
export const USER_FOLDER_COLOR = '#2f7ce6';
export const FAVORITES_CATEGORY = 'favorites';

export interface FavoriteSummary {
  id: string;
  name: string;
  /** Catalog sound of the favorite; none for an SF2 added by the user. */
  sound?: FixedSoundDefinition | null;
  /** Favorito com o Vocoder no módulo. */
  vocoder?: boolean;
}

/** Preset inteiro salvo em Favorites › Presets. */
export interface PresetFavoriteSummary {
  id: string;
  name: string;
  /** Cor do preset (a mesma do botão dele). */
  color: string;
}

export type FavoritesKind = 'timbres' | 'presets';

/** Botão View: 'split' (verde) = coluna de categorias e 3 por linha; 'bands' (amarelo) = faixas e 4 por linha, como antes. */
export type LibraryLayout = 'split' | 'bands';

/** O que a biblioteca mostra além da pasta: a categoria escolhida na segunda coluna e os presets favoritos. */
export interface SoundLibraryView {
  /** Posição da categoria escolhida dentro da pasta; sem valor, a que tem o timbre do módulo (ou a primeira). */
  section?: number | null;
  favoritesKind?: FavoritesKind;
  presetFavorites?: readonly PresetFavoriteSummary[];
  layout?: LibraryLayout;
  /** Bronze Drummer (Windows/macOS antigo): no fim da coluna, com o Vocoder embaixo; com cadeado sem a biblioteca. */
  drummer?: { locked: boolean } | null;
}

export interface FavoriteSection {
  name: string;
  color: string;
  favorites: FavoriteSummary[];
}

/**
 * Favorites split by the category of their timbre. Premium bands use the color of the normal
 * category, so Grand Pianos (Premium) and Grand Piano (Pro) stay together.
 */
export function favoriteSections(
  favorites: readonly FavoriteSummary[],
  categories: readonly SoundCatalogCategory[],
): FavoriteSection[] {
  const sections: FavoriteSection[] = categories
    .filter(({ sounds }) => sounds.some((sound) => !sound.section))
    .map(({ name, color }) => ({ name, color, favorites: [] }));
  for (const { section, color } of categories.flatMap(({ sounds }) => sounds)) {
    if (section && !sections.some((item) => item.color === color || item.name === section)) {
      sections.push({ name: section, color, favorites: [] });
    }
  }
  const user: FavoriteSection = { name: 'User', color: USER_SOUNDFONT_COLOR, favorites: [] };
  for (const favorite of favorites) {
    const { sound } = favorite;
    ((sound && sections.find(({ color }) => color === sound.color)) || user).favorites.push(favorite);
  }
  return [...sections, user].filter((section) => section.favorites.length > 0);
}

export interface SoundLibrarySection {
  /** Without a name the sounds are listed without a band. */
  name: string | null;
  color: string;
  sounds: FixedSoundDefinition[];
}

export interface SoundLibraryFolder {
  id: string;
  name: string;
  color: string;
  notice?: string;
  categoryIds: string[];
  sections: SoundLibrarySection[];
}

/**
 * What the library shows: folders (Premium, Pro, Lite) with their sounds split by bands.
 * Presentation only: every sound stays in its own catalog category.
 */
export function soundLibraryFolders(categories: readonly SoundCatalogCategory[]): SoundLibraryFolder[] {
  const folders: SoundLibraryFolder[] = [];
  // Folders of their own (Especiales) come after the others.
  const extra: SoundLibraryFolder[] = [];
  for (const category of categories) {
    const { id, name, color } = category.group ?? category;
    let folder = folders.find((item) => item.id === id);
    if (!folder) {
      folder = { id, name, color, categoryIds: [], sections: [] };
      folders.push(folder);
    }
    folder.categoryIds.push(category.id);
    folder.notice ??= category.notice;
    const sections: SoundLibrarySection[] = [];
    for (const sound of category.sounds) {
      if (sound.folder) {
        let own = extra.find((item) => item.id === sound.folder?.id);
        if (!own) {
          own = { ...sound.folder, categoryIds: [], sections: [{ name: null, color: sound.folder.color, sounds: [] }] };
          extra.push(own);
        }
        if (!own.categoryIds.includes(category.id)) own.categoryIds.push(category.id);
        own.sections[0]?.sounds.push(sound);
        continue;
      }
      const sectionName = sound.section ?? (category.group ? category.name : null);
      const section = sections.find((item) => item.name === sectionName);
      if (section) section.sounds.push(sound);
      else sections.push({ name: sectionName, color: sound.color, sounds: [sound] });
    }
    folder.sections.push(...sections);
  }
  // Folder order: Pro, Premium, Lite and Especiales. Especiales in bronze, the others in dark gray.
  const order = ['pro', 'category-20', 'category-19', 'especiales'];
  const rank = (id: string) => { const at = order.indexOf(id); return at < 0 ? order.length : at; };
  return [...folders, ...extra]
    .map((folder, index) => ({ folder, index }))
    .sort((left, right) => rank(left.folder.id) - rank(right.folder.id) || left.index - right.index)
    .map(({ folder }) => ({ ...folder, color: folder.id === 'especiales' ? '#cd7f32' : '#484848' }));
}

/** Badge of a favorite: the folder its timbre comes from (Especiales, Premium, Pro or Lite). */
export function soundFolderName(sound: FixedSoundDefinition, categories: readonly SoundCatalogCategory[]): string | null {
  if (sound.folder) return sound.folder.name;
  const category = categories.find(({ id }) => id === sound.category);
  return category ? (category.group ?? category).name : null;
}

/** Folder with this id, or the one that holds this catalog category. */
export function findSoundLibraryFolder(folders: readonly SoundLibraryFolder[], id: string): SoundLibraryFolder | undefined {
  return folders.find((folder) => folder.id === id) ?? folders.find((folder) => folder.categoryIds.includes(id));
}

export function soundButtonStyle(color: string): string {
  return `--sound-button-color:${color}`;
}

// The library opens on the folder that shows the module's timbre (Especiales shares Premium's category).
function folderShowingSound(
  folders: readonly SoundLibraryFolder[],
  categoryId: string,
  timbreId: string | null,
): SoundLibraryFolder | undefined {
  if (!timbreId?.startsWith('fixed:')) return undefined;
  const soundId = timbreId.slice('fixed:'.length);
  return folders.find((folder) => folder.categoryIds.includes(categoryId)
    && folder.sections.some(({ sounds }) => sounds.some(({ id }) => id === soundId)));
}

export function createSoundSelectionMarkup(
  selectedCategory: SoundCategoryId,
  categories: readonly SoundCatalogCategory[],
  useTabletKeyboard = false,
  installedSoundIds: ReadonlySet<string> = new Set(),
  selectedTimbreId: string | null = null,
  seenSoundIds: ReadonlySet<string> = new Set(),
  favorites: readonly FavoriteSummary[] = [],
  lockedSoundIds: ReadonlySet<string> = new Set(),
  view: SoundLibraryView = {},
): string {
  const folders = soundLibraryFolders(categories);
  const activeCategory = selectedCategory === 'user' || selectedCategory === FAVORITES_CATEGORY
    ? selectedCategory
    : (folderShowingSound(folders, selectedCategory, selectedTimbreId)
      ?? findSoundLibraryFolder(folders, selectedCategory) ?? folders[0])?.id ?? '';
  const categoryButtons = folders.map((category) => {
    const isSelected = category.id === activeCategory;
    // A categoria carrega o "new" enquanto tiver ao menos um timbre não visto
    // ainda; some sozinha quando o usuário já abriu todos os de dentro dela.
    const hasNewSound = category.sections.some(({ sounds }) => sounds.some((sound) => !seenSoundIds.has(sound.id)));
    return `
      <button
        class="sound-category-button${isSelected ? ' is-selected' : ''}${hasNewSound ? ' is-new' : ''}"
        type="button"
        data-sound-category="${escapeMarkup(category.id)}"
        aria-pressed="${isSelected}"
        style="${soundButtonStyle(category.color)}"
      >${escapeMarkup(category.name)}${hasNewSound ? '<i class="fixed-sound-new-badge" aria-hidden="true">new</i>' : ''}</button>
    `;
  }).join('');

  return `
    <section class="sound-browser" aria-label="Categorias de timbres">
      <nav class="sound-browser__categories${folders.length ? ' has-drummer' : ''}${view.drummer ? '' : ' is-vocoder-only'}" aria-label="Categorias">
        <button class="sound-category-button${activeCategory === 'user' ? ' is-selected' : ''}" type="button" data-sound-category="user" style="${soundButtonStyle(USER_FOLDER_COLOR)}" aria-pressed="${activeCategory === 'user'}">User</button>
        <button class="sound-category-button${activeCategory === FAVORITES_CATEGORY ? ' is-selected' : ''}" type="button" data-sound-category="${FAVORITES_CATEGORY}" style="${soundButtonStyle(FAVORITES_COLOR)}" aria-pressed="${activeCategory === FAVORITES_CATEGORY}">Favorites</button>
        <span class="sound-category-divider" aria-hidden="true"></span>
        ${categoryButtons || '<p class="sound-browser__empty">Nenhuma categoria de fábrica disponível para este módulo.</p>'}
        ${view.drummer && folders.length ? `<button class="sound-category-button drummer-library-button" type="button" data-drummer-open
          style="${soundButtonStyle('#d62f2f')}"${view.drummer.locked ? ' aria-description="Desbloqueie a biblioteca para usar o Bronze Drummer"' : ''}>${view.drummer.locked ? '🔒 ' : ''}Bronze Drummer</button>` : ''}
        ${folders.length ? `<button class="sound-category-button drummer-library-button vocoder-library-button" type="button" data-vocoder-open
          style="${soundButtonStyle(VOCODER_COLOR)}">${VOCODER_NAME}</button>` : ''}
      </nav>
      <div class="sound-browser__content">
        ${activeCategory ? createSoundCategoryContentMarkup(activeCategory, categories, useTabletKeyboard, installedSoundIds, selectedTimbreId, seenSoundIds, favorites, lockedSoundIds, view) : createEmptyCatalogMarkup()}
      </div>
    </section>
  `;
}

export function createSoundCategoryContentMarkup(
  categoryId: SoundCategoryId,
  categories: readonly SoundCatalogCategory[],
  _useTabletKeyboard = false,
  installedSoundIds: ReadonlySet<string> = new Set(),
  selectedTimbreId: string | null = null,
  seenSoundIds: ReadonlySet<string> = new Set(),
  favorites: readonly FavoriteSummary[] = [],
  lockedSoundIds: ReadonlySet<string> = new Set(),
  view: SoundLibraryView = {},
): string {
  const bands = view.layout === 'bands';
  if (categoryId === FAVORITES_CATEGORY) {
    if (bands) return createBandedFavoritesMarkup(favorites, categories, view.presetFavorites ?? []);
    return createFavoritesMarkup(favorites, categories, view.presetFavorites ?? [], view.favoritesKind ?? 'timbres');
  }
  if (categoryId !== 'user') {
    const category = findSoundLibraryFolder(soundLibraryFolders(categories), categoryId);
    if (!category) return createEmptyCatalogMarkup();
    const soundCount = category.sections.reduce((total, { sounds }) => total + sounds.length, 0);
    const chosen = librarySectionIndex(category, view.section, selectedTimbreId);
    const section = category.sections[chosen];
    if (bands) {
      // Jeito antigo: todas as categorias da pasta em faixas, 4 por linha.
      return `
      <section class="fixed-sound-panel" data-sound-folder="${escapeMarkup(category.id)}">
        <header class="fixed-sound-panel__header">
          <h3>${escapeMarkup(category.name)}</h3>
          <div class="fixed-sound-panel__actions">
            <span class="fixed-sound-category-count">${soundCount} ${soundCount === 1 ? 'timbre' : 'timbres'}</span>
            <button class="fixed-sound-clean" type="button" data-sound-clean
              aria-label="Deixar o modulo sem timbre selecionado">Clean</button>
          </div>
        </header>
        ${category.notice ? `<p class="fixed-sound-notice" role="note">${escapeMarkup(category.notice)}</p>` : ''}
        <div class="fixed-sound-sections">
        ${category.sections.map((item) => `
        <section class="fixed-sound-section" style="--section-rows:${Math.ceil(item.sounds.length / 4)}">
        ${item.name ? `<h4 class="fixed-sound-band"><span>${escapeMarkup(item.name)}</span></h4>` : ''}
        <div class="fixed-sound-grid">
          ${item.sounds.map((sound) => fixedSoundButton(sound, installedSoundIds, selectedTimbreId, seenSoundIds, lockedSoundIds)).join('')}
        </div>
        </section>
        `).join('') || '<p class="sound-browser__empty">Nenhum timbre cadastrado nesta categoria.</p>'}
        </div>
      </section>
    `;
    }
    return `
      <section class="fixed-sound-panel has-library-split" data-sound-folder="${escapeMarkup(category.id)}">
        <header class="fixed-sound-panel__header">
          <h3>${escapeMarkup(category.name)}</h3>
          <div class="fixed-sound-panel__actions">
            <span class="fixed-sound-category-count">${soundCount} ${soundCount === 1 ? 'timbre' : 'timbres'}</span>
            <button class="fixed-sound-clean" type="button" data-sound-clean
              aria-label="Deixar o modulo sem timbre selecionado">Clean</button>
          </div>
        </header>
        ${category.notice ? `<p class="fixed-sound-notice" role="note">${escapeMarkup(category.notice)}</p>` : ''}
        <div class="library-split">
          <nav class="library-sections" aria-label="Categorias de ${escapeMarkup(category.name)}">
            ${category.sections.map((item, index) => librarySectionButton(
              item.name ?? category.name, item.color, index === chosen, `data-sound-section="${index}"`)).join('')}
          </nav>
          <div class="fixed-sound-sections">
            ${section ? `
            <section class="fixed-sound-section" style="--section-rows:${Math.ceil(section.sounds.length / 3)}">
            <div class="fixed-sound-grid">
              ${section.sounds.map((sound) => fixedSoundButton(sound, installedSoundIds, selectedTimbreId, seenSoundIds, lockedSoundIds)).join('')}
            </div>
            </section>` : '<p class="sound-browser__empty">Nenhum timbre cadastrado nesta categoria.</p>'}
          </div>
        </div>
      </section>
    `;
  }
  return createUserSoundfontMarkup();
}

/** Categoria aberta na segunda coluna: a pedida, ou a que tem o timbre do módulo, ou a primeira. */
export function librarySectionIndex(folder: SoundLibraryFolder, requested: number | null | undefined, selectedTimbreId: string | null): number {
  if (typeof requested === 'number' && Number.isInteger(requested) && requested >= 0 && requested < folder.sections.length) return requested;
  const soundId = selectedTimbreId?.startsWith('fixed:') ? selectedTimbreId.slice('fixed:'.length) : null;
  const holding = soundId ? folder.sections.findIndex(({ sounds }) => sounds.some(({ id }) => id === soundId)) : -1;
  return holding >= 0 ? holding : 0;
}

export function librarySectionButton(name: string, color: string, selected: boolean, data: string): string {
  return `<button class="library-section-button${selected ? ' is-selected' : ''}" type="button" ${data}
    style="${soundButtonStyle(color)}" aria-pressed="${selected}"><span>${escapeMarkup(name)}</span></button>`;
}

export function fixedSoundButton(
  sound: FixedSoundDefinition,
  installedSoundIds: ReadonlySet<string>,
  selectedTimbreId: string | null,
  seenSoundIds: ReadonlySet<string>,
  lockedSoundIds: ReadonlySet<string>,
): string {
  // Biblioteca bloqueada: o timbre aparece com cadeado (igual ao iPad) e o toque abre o desbloqueio.
  if (lockedSoundIds.has(sound.id)) {
    return `
    <button class="is-locked" type="button" data-fixed-sound-id="${escapeMarkup(sound.id)}" data-fixed-sound-locked style="${soundButtonStyle(sound.color)}" aria-label="${escapeMarkup(sound.name)}. Bloqueado: desbloqueie a biblioteca">
      <span>${escapeMarkup(sound.name)}</span><small>🔒 Desbloquear biblioteca</small>
    </button>
  `;
  }
  const installed = installedSoundIds.has(sound.id);
  const selected = selectedTimbreId === `fixed:${sound.id}`;
  const isNew = !seenSoundIds.has(sound.id);
  return `
    <button class="${installed ? 'is-installed' : 'is-downloadable'}${selected ? ' is-current-timbre' : ''}${isNew ? ' is-new' : ''}" type="button" data-fixed-sound-id="${escapeMarkup(sound.id)}" style="${soundButtonStyle(sound.color)}" aria-current="${selected}" aria-label="${escapeMarkup(sound.name)}. ${installed ? 'Baixado' : 'Não baixado'}${selected ? '. Selecionado neste módulo' : ''}${isNew ? '. Timbre novo' : ''}">
      <span>${escapeMarkup(sound.name)}</span><small>${installed ? 'No dispositivo' : 'Baixar'}</small>${isNew ? '<i class="fixed-sound-new-badge" aria-hidden="true">new</i>' : ''}<i class="fixed-sound-progress" data-fixed-sound-progress aria-hidden="true"></i>
    </button>
  `;
}

function moduleFavoriteButton(favorite: FavoriteSummary, color: string, categories: readonly SoundCatalogCategory[]): string {
  return `
          <button class="is-installed" type="button" data-module-favorite-id="${escapeMarkup(favorite.id)}"
            data-module-favorite-name="${escapeMarkup(favorite.name)}" style="${soundButtonStyle(color)}"
            aria-label="${escapeMarkup(favorite.name)}. Favorito">
            <span>${escapeMarkup(favorite.name)}</span><small class="favorite-origin">${escapeMarkup((favorite.sound && soundFolderName(favorite.sound, categories)) || (favorite.vocoder ? VOCODER_NAME : 'User'))}</small>
          </button>`;
}

function presetFavoriteButton(favorite: PresetFavoriteSummary): string {
  return `
          <button class="is-installed" type="button" data-preset-favorite-id="${escapeMarkup(favorite.id)}"
            data-preset-favorite-name="${escapeMarkup(favorite.name)}" style="${soundButtonStyle(favorite.color)}"
            aria-label="${escapeMarkup(favorite.name)}. Preset favorito">
            <span>${escapeMarkup(favorite.name)}</span><small class="favorite-origin">Preset</small>
          </button>`;
}

/** View amarelo: favoritos em faixas por categoria (como antes) e os presets numa faixa Presets no fim. */
export function createBandedFavoritesMarkup(
  favorites: readonly FavoriteSummary[],
  categories: readonly SoundCatalogCategory[],
  presetFavorites: readonly PresetFavoriteSummary[] = [],
): string {
  const count = favorites.length + presetFavorites.length;
  const band = (name: string, rows: number, tiles: string) => `
      <section class="fixed-sound-section" style="--section-rows:${Math.ceil(rows / 4)}">
      <h4 class="fixed-sound-band"><span>${escapeMarkup(name)}</span></h4>
      <div class="fixed-sound-grid">${tiles}</div>
      </section>`;
  const bands = favoriteSections(favorites, categories)
    .map((section) => band(section.name, section.favorites.length,
      section.favorites.map((favorite) => moduleFavoriteButton(favorite, section.color, categories)).join('')))
    .concat(presetFavorites.length ? [band('Presets', presetFavorites.length, presetFavorites.map(presetFavoriteButton).join(''))] : [])
    .join('');
  return `
    <section class="fixed-sound-panel favorites-panel" data-favorites-panel>
      <header class="fixed-sound-panel__header">
        <h3>Favorites</h3>
        <div class="fixed-sound-panel__actions">
          <span class="fixed-sound-category-count">${count} ${count === 1 ? 'favorito' : 'favoritos'}</span>
        </div>
      </header>
      <div class="fixed-sound-sections">
      ${bands || '<p class="sound-browser__empty">Nenhum favorito salvo. Segure o Settings de um módulo (clique direito no computador) para salvar o timbre com toda a configuração.</p>'}
      </div>
    </section>
  `;
}

/** Favorites: a segunda coluna tem Timbres (módulos salvos) e Presets (presets inteiros, com o selo Preset). */
export function createFavoritesMarkup(
  favorites: readonly FavoriteSummary[],
  categories: readonly SoundCatalogCategory[],
  presetFavorites: readonly PresetFavoriteSummary[] = [],
  kind: FavoritesKind = 'timbres',
): string {
  const count = kind === 'presets' ? presetFavorites.length : favorites.length;
  const noun = kind === 'presets' ? (count === 1 ? 'preset' : 'presets') : (count === 1 ? 'timbre' : 'timbres');
  const timbres = favoriteSections(favorites, categories)
    .flatMap((section) => section.favorites.map((favorite) => moduleFavoriteButton(favorite, section.color, categories))).join('');
  const presets = presetFavorites.map(presetFavoriteButton).join('');
  const empty = kind === 'presets'
    ? 'Nenhum preset favorito. Abra o menu de um preset (clique direito no computador, ou segure o preset) e toque em Salvar nos Favoritos.'
    : 'Nenhum favorito salvo. Segure o Settings de um módulo (clique direito no computador) para salvar o timbre com toda a configuração.';
  const tiles = kind === 'presets' ? presets : timbres;
  return `
    <section class="fixed-sound-panel favorites-panel has-library-split" data-favorites-panel data-favorites-kind="${kind}">
      <header class="fixed-sound-panel__header">
        <h3>Favorites</h3>
        <div class="fixed-sound-panel__actions">
          <span class="fixed-sound-category-count">${count} ${noun}</span>
        </div>
      </header>
      <div class="library-split">
        <nav class="library-sections" aria-label="Favorites">
          ${librarySectionButton('Timbres', FAVORITES_COLOR, kind === 'timbres', 'data-favorites-kind="timbres"')}
          ${librarySectionButton('Presets', FAVORITES_COLOR, kind === 'presets', 'data-favorites-kind="presets"')}
        </nav>
        <div class="fixed-sound-sections">
          ${tiles ? `<section class="fixed-sound-section"><div class="fixed-sound-grid">${tiles}</div></section>`
            : `<p class="sound-browser__empty">${empty}</p>`}
        </div>
      </div>
    </section>
  `;
}

/** Sem a biblioteca desbloqueada, User guarda no máximo 10 SF2: para colocar outro, apaga-se um. */
export const LOCKED_USER_SOUNDFONT_LIMIT = 10;
export const LOCKED_USER_SOUNDFONT_MESSAGE = 'Sem a biblioteca desbloqueada, User aceita até 10 SF2. Apague um SF2 (segure o botão dele) para adicionar outro.';

export function userSoundfontLimitReached(count: number, libraryUnlocked: boolean): boolean {
  return !libraryUnlocked && count >= LOCKED_USER_SOUNDFONT_LIMIT;
}

export function createUserSoundfontMarkup(): string {
  return `
    <section class="user-sf2-panel">
      <header class="user-sf2-panel__header">
        <h3>User</h3>
        <span data-user-sf2-total>Total - 0 GB</span>
        <button class="fixed-sound-clean" type="button" data-sound-clean
          aria-label="Deixar o modulo sem timbre selecionado">Clean</button>
        <p class="user-sf2-load-status" data-user-sf2-load-status role="status" aria-live="polite"></p>
      </header>
      <div class="user-sf2-list" data-user-sf2-list><span class="loading-orbit" aria-hidden="true"></span></div>
      <button class="user-sf2-add" type="button" data-user-sf2-action="choose-file"><span>Add SF2</span><small data-user-sf2-count hidden></small><strong aria-hidden="true">+</strong></button>
      <input
        class="user-sf2-file"
        type="file"
        accept=".sf2"
        data-user-sf2-file
        hidden
      >
    </section>
  `;
}

function createEmptyCatalogMarkup(): string {
  return '<p class="sound-browser__empty">A biblioteca ainda não possui timbres nesta área.</p>';
}

function escapeMarkup(value: string): string {
  return value.replace(/[&<>"']/g, (character) => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;',
  })[character] ?? character);
}

export type { SoundCategoryId };
