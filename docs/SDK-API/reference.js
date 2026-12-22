const search = document.querySelector('[data-api-search]');
const languageLink = document.querySelector('.language-switch a');
if (languageLink) {
  languageLink.addEventListener('click', () => { languageLink.hash = location.hash; });
}
if (search) {
  const entries = [...document.querySelectorAll('.api-entry')];
  const searchable = entries.map(entry => [...entry.querySelectorAll('.api-heading,pre,.description')]
    .map(part => part.textContent.toLowerCase()).join(' '));
  const status = document.querySelector('[data-result-count]');
  const empty = document.querySelector('.search-empty');
  search.addEventListener('input', () => {
    const query = search.value.trim().toLowerCase();
    let count = 0;
    entries.forEach((entry, index) => {
      entry.hidden = !searchable[index].includes(query);
      if (!entry.hidden) count++;
    });
    document.querySelectorAll('.api-group').forEach(group => {
      group.hidden = ![...group.querySelectorAll('.api-entry')].some(entry => !entry.hidden);
    });
    status.textContent = `${count} / ${entries.length} ${status.dataset.label}`;
    empty.hidden = count !== 0;
  });
  window.addEventListener('hashchange', () => {
    const target = document.getElementById(location.hash.slice(1));
    if (search.value && target?.closest('[hidden]')) {
      search.value = '';
      search.dispatchEvent(new Event('input'));
      target.scrollIntoView();
    }
  });
  document.addEventListener('keydown', event => {
    if (event.key === '/' && !['INPUT','TEXTAREA'].includes(document.activeElement.tagName)) {
      event.preventDefault(); search.focus();
    }
  });
}
