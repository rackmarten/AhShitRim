// Writes the picks downloaded from the voice picker page (voice-picks.json) into
// protocol/cpp/voice_lines.h: the keys' between its "picks" markers, the dialogue categories' (CJ's
// answers in Skyrim's conversations) between its "dialogue picks" markers, and the shouts' (his
// Thu'um, one pick list per shout and word count, "shout.<key>.<words>", and "shout.generic") between
// its "shout picks" markers, and the situations' (CJ talking on his own, "situation.<key>") between its
// "situation picks" markers. A dialogue category with no picks gets its defaults: CJ's calm lines (the
// CR and CR2 voices) of the San Andreas speech contexts nearest it, from ply-speech.json; the generic
// shout pool with none gets his angry fight lines; a situation with none is left empty (San Andreas
// picks) unless San Andreas has no pick of CJ's for it, and then holds his calm lines (CR, CR2) of that
// context. The shouts come from protocol/cpp/thuum.h's kShouts, the situations from
// protocol/cpp/situations.h's kTriggers. Rebuild afterwards.
//
// Usage: node scripts/voice-picker/apply.mjs [path/to/voice-picks.json]
//        node scripts/voice-picker/apply.mjs --defaults             the dialogue, shout and situation blocks, all defaults
//        node scripts/voice-picker/apply.mjs --dialogue-defaults    only the dialogue block, all defaults
//        node scripts/voice-picker/apply.mjs --situation-defaults   only the situation block, all defaults
// Without a path it reads voice-picks.json from your Downloads folder. A file with no dialogue (or no
// shout, or no situation) picks leaves that block as it is.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '../..');
const header = path.join(repo, 'protocol', 'cpp', 'voice_lines.h');
const table = JSON.parse(fs.readFileSync(path.join(here, 'ply-speech.json'), 'utf8'));

// Category -> its array in voice_lines.h and the contexts its defaults come from.
const kDialogue = {
    greet: ['kGreet', ['GENERIC_HI_MALE']],
    agree: ['kAgree', ['AGREE_TO_DO_DRIVEBY', 'SOLICIT_GEN_YES']],
    refuse: ['kRefuse', ['SOLICIT_GEN_NO', 'GANGBANG_NO']],
    ask: ['kAsk', ['UH_HUH']],
    threaten: ['kThreaten', ['PULL_GUN']],
    joke: ['kJoke', ['CASINO_WIN']],
    goodbye: ['kGoodbye', ['SHOP_LEAVE']],
};
const kDefaultVoices = ['CR', 'CR2'];
// The generic shout pool's defaults: CJ's angry moods (gang, and wanted 2-3) in a fight.
const kShoutDefaults = [['FIGHT'], ['AG', 'AG2', 'AR', 'AR2']];

// The shout table, from thuum.h (one Shout{ file, formId, key, name } per line).
function shouts() {
    const text = fs.readFileSync(path.join(repo, 'protocol', 'cpp', 'thuum.h'), 'utf8');
    return [...text.matchAll(/Shout\{ "([^"]+)", 0x([0-9A-Fa-f]+), "([^"]+)", "([^"]+)" \}/g)].map(m => ({ file: m[1], formId: m[2], key: m[3], name: m[4] }));
}

// The situation table, from situations.h (one Info{ key, name, context, chance, repeat, defaults } per line).
function situations() {
    const text = fs.readFileSync(path.join(repo, 'protocol', 'cpp', 'situations.h'), 'utf8');
    return [...text.matchAll(/Info\{ "([^"]+)", "([^"]+)", \d+, [^,]+, [^,]+, "([^"]*)" \}/g)].map(m => ({ key: m[1], name: m[2], defaults: m[3] }));
}

// "pull-gun" -> "kPullGunLines", its array in voice_lines.h.
const situationArray = key => `k${key.split('-').map(w => w[0].toUpperCase() + w.slice(1)).join('')}Lines`;

function contextLines(names, voices = kDefaultVoices) {
    const lines = [];
    for (const name of names) {
        const ctx = table.contexts.find(c => c.name === name);
        if (!ctx) throw new Error(`no context ${name} in ply-speech.json`);
        for (const voice of voices) {
            const v = table.voices.indexOf(voice), r = ctx.ranges[v];
            for (let s = r ? r[0] : 1; r && s <= r[1]; s++) lines.push({ bank: table.firstBank + v, sound: s, voice, context: name });
        }
    }
    return lines;
}

function checked(lines) {
    const sorted = [...lines].sort((a, b) => a.bank - b.bank || a.sound - b.sound);
    for (const l of sorted) {
        if (!(l.bank >= 690 && l.bank <= 709 && l.sound >= 0 && l.sound < 400)) throw new Error(`not one of CJ's lines: ${JSON.stringify(l)}`);
    }
    return sorted;
}

// The shout picks already written in the header, by column ("shout.<key>.<words>"): every shout ships with one, and
// a column the picker has no picks for keeps what the header has, so exporting one shout's column swaps only that one.
function writtenShoutPicks(text) {
    const columns = {};
    for (const m of text.matchAll(/ShoutPick\{ "([a-z-]+)", (\d), \{ (\d+), (\d+) \} \},\s+\/\/ (\S+) (.*)/g)) {
        (columns[`shout.${m[1]}.${m[2]}`] ??= []).push({ bank: Number(m[3]), sound: Number(m[4]), voice: m[5], context: m[6].trim() });
    }
    return columns;
}

// The shout picks, in kShouts' order and by words, as ShoutPick entries: the picker's column, else the header's.
function shoutArray(picks, written) {
    const rows = [];
    for (const shout of shouts()) {
        for (let words = 1; words <= 3; words++) {
            const column = `shout.${shout.key}.${words}`;
            for (const l of checked(picks[column]?.length ? picks[column] : written[column] ?? [])) {
                rows.push(`        ShoutPick{ "${shout.key}", ${words}, { ${l.bank}, ${l.sound} } },  // ${l.voice} ${l.context}`);
            }
        }
    }
    if (!rows.length) return '    inline constexpr std::array<ShoutPick, 0> kShoutPicks{};\n';
    return `    inline constexpr std::array kShoutPicks{\n${rows.join('\n')}\n    };\n`;
}

function array(name, lines = []) {
    const sorted = checked(lines);
    if (!sorted.length) return `    inline constexpr std::array<Line, 0> ${name}{};\n`;
    const rows = sorted.map(l => `        Line{ ${l.bank}, ${l.sound} },  // ${l.voice} ${l.context}`).join('\n');
    return `    inline constexpr std::array ${name}{\n${rows}\n    };\n`;
}

function replaceBlock(text, begin, end, body) {
    const a = text.indexOf(begin), b = text.indexOf(end);
    if (a < 0 || b < a) throw new Error(`no "${begin.trim()}" markers in ${header}`);
    return text.slice(0, a + begin.length) + body + text.slice(b);
}

const dialogueDefaults = process.argv.includes('--dialogue-defaults');
const situationDefaults = process.argv.includes('--situation-defaults');
const allDefaults = process.argv.includes('--defaults');
const defaultsOnly = dialogueDefaults || situationDefaults || allDefaults;
const file = process.argv.slice(2).find(a => !a.startsWith('--')) ?? path.join(os.homedir(), 'Downloads', 'voice-picks.json');
const picks = defaultsOnly ? {} : JSON.parse(fs.readFileSync(file, 'utf8'));
let text = fs.readFileSync(header, 'utf8');
if (!defaultsOnly) {
    text = replaceBlock(text, '    // --- picks (scripts/voice-picker/apply.mjs) ---\n', '    // --- end of picks ---\n',
        array('kInsult', picks.insult) + array('kSwear', picks.swear));
    console.log(`${picks.insult?.length ?? 0} insult and ${picks.swear?.length ?? 0} swear lines written`);
}
for (const key of Object.keys(picks).filter(k => k.startsWith('shout.') && k !== 'shout.generic')) {
    const [, shout, words] = key.split('.');
    if (!shouts().some(s => s.key === shout) || !['1', '2', '3'].includes(words)) throw new Error(`no such shout column in thuum.h: ${key}`);
}
if ((defaultsOnly && !situationDefaults) || Object.keys(kDialogue).some(c => picks[c]?.length)) {
    const body = Object.entries(kDialogue).map(([c, [name, contexts]]) => array(name, picks[c]?.length ? picks[c] : contextLines(contexts))).join('');
    text = replaceBlock(text, '    // --- dialogue picks (scripts/voice-picker/apply.mjs) ---\n', '    // --- end of dialogue picks ---\n', body);
    console.log('dialogue lines written: ' + Object.keys(kDialogue).map(c => `${c} ${picks[c]?.length ? 'picked' : 'defaults'}`).join(', '));
}
if (allDefaults || Object.keys(picks).some(k => k.startsWith('shout.') && picks[k]?.length)) {
    const generic = picks['shout.generic']?.length ? picks['shout.generic'] : contextLines(...kShoutDefaults);
    text = replaceBlock(text, '    // --- shout picks (scripts/voice-picker/apply.mjs) ---\n', '    // --- end of shout picks ---\n',
        shoutArray(picks, writtenShoutPicks(text)) + array('kShoutGeneric', generic));
    const columns = Object.keys(picks).filter(k => k.startsWith('shout.') && k !== 'shout.generic' && picks[k]?.length);
    console.log(`shout lines written: ${columns.length} shout columns picked, generic ${picks['shout.generic']?.length ? 'picked' : 'defaults'}`);
}
for (const key of Object.keys(picks).filter(k => k.startsWith('situation.'))) {
    if (!situations().some(s => `situation.${s.key}` === key)) throw new Error(`no such situation in situations.h: ${key}`);
}
if (allDefaults || situationDefaults || Object.keys(picks).some(k => k.startsWith('situation.') && picks[k]?.length)) {
    const body = situations().map(s => {
        const picked = picks[`situation.${s.key}`];
        return array(situationArray(s.key), picked?.length ? picked : s.defaults ? contextLines([s.defaults]) : []);
    }).join('');
    text = replaceBlock(text, '    // --- situation picks (scripts/voice-picker/apply.mjs) ---\n', '    // --- end of situation picks ---\n', body);
    console.log('situation lines written: ' + situations().map(s => `${s.key} ${picks[`situation.${s.key}`]?.length ? 'picked' : s.defaults ? 'defaults' : 'San Andreas picks'}`).join(', '));
}
fs.writeFileSync(header, text);
console.log(`to ${path.relative(repo, header)}`);
