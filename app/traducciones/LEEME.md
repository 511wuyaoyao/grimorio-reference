English · [Español](LEEME.es.md)

# Translations

The interface is written in Spanish (`qsTr("…")` in QML, `tr("…")` in C++) and
translated to English and Simplified Chinese here. The `.ts` files are the translation sources;
the `.qm` files are their compiled forms, committed so that building does not
need the Linguist tools. `main.cpp` loads it when the language in settings is
English or Simplified Chinese, including when selected from the system locale.

Text built in JavaScript (plurals, the names of search filters) does not go
through `qsTr`: `textos.js` and `consulta.js` check `Qt.uiLanguage` and write
all three languages there.

After adding or changing texts, with the Qt 6 `lupdate` and `lrelease`
(Ubuntu package `qt6-l10n-tools`), from `app/`:

```sh
lupdate -locations none -no-obsolete -source-language es -target-language en \
    qml src -ts traducciones/grimorio_en.ts
# translate the new entries (Qt Linguist, or edit the .ts by hand)
lrelease traducciones/grimorio_en.ts -qm traducciones/grimorio_en.qm

lupdate -locations none -no-obsolete -source-language es -target-language zh_CN \
    qml src -ts traducciones/grimorio_zh_CN.ts
lrelease traducciones/grimorio_zh_CN.ts -qm traducciones/grimorio_zh_CN.qm
```

The search language (`tipo:`, `estrellas:`…) is shared by all languages: the
core understands the Spanish and the English field names (`filtro.rs`), and the
buttons write parser-compatible English names in Chinese mode.

Chinese UI mode translates common Rust core messages in `idioma.rs`; the
remaining core messages fall back to English. The CLI has Chinese command descriptions and common output; some secondary messages remain in Spanish.
