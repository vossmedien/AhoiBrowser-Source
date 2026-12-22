// Tools the bridge answers itself. They are not part of the ACP contract, so
// they carry the prefix "bridge." and cannot be used as batch steps.
import { chooseProfile } from './profiles.mjs';
import { writePrivateFile } from './secrets.mjs';

export const BRIDGE_TOOLS = Object.freeze([
  {
    name: 'bridge.profile',
    description:
      'Zeigt, in welchen Profilen die Steuerung aktiv ist, und wählt mit "profile" eines davon für diese Sitzung aus.',
    inputSchema: {
      type: 'object',
      properties: {
        profile: {
          type: 'string',
          minLength: 1,
          description: 'Ordner- oder Anzeigename des Profils, z. B. "Profile 2"',
        },
      },
    },
    annotations: { readOnlyHint: false, destructiveHint: false },
  },
  {
    name: 'bridge.save_value',
    description:
      'Wertet "expression" im Tab aus und schreibt den Text in eine neue Datei mit Modus 0600, ohne ihn auszugeben. Für Schlüssel und andere Geheimnisse. Antwortet mit Pfad und Länge.',
    inputSchema: {
      type: 'object',
      required: ['tabId', 'expression', 'name'],
      properties: {
        tabId: { type: 'string' },
        expression: { type: 'string', minLength: 1, maxLength: 1048576 },
        name: {
          type: 'string',
          maxLength: 80,
          description: 'Nur der Dateiname; vorhandene Dateien werden nie ersetzt',
        },
        frameId: { type: 'string', maxLength: 64 },
      },
    },
    annotations: { readOnlyHint: false, destructiveHint: false },
  },
]);

/** `session` holds the profile choice; `client` is the ACP connection. */
export async function callBridgeTool(name, args, { session, client, valueDir }) {
  if (name === 'bridge.save_value') {
    const { tabId, expression, frameId } = args;
    const result = await client.call('page.evaluate', {
      tabId,
      expression,
      ...(frameId === undefined ? {} : { frameId }),
    });
    const value = result?.value;
    if (typeof value !== 'string' || value.length === 0) {
      throw new Error('the expression did not return a non-empty string');
    }
    const path = writePrivateFile(valueDir, String(args.name), value);
    return { path, characters: value.length };
  }
  if (args.profile !== undefined) {
    if (session.fixed) {
      throw new Error('this bridge was started with a fixed --socket');
    }
    const chosen = chooseProfile(await session.profiles(), String(args.profile));
    session.profile = chosen.directory;
    // The next call opens a connection to the chosen profile.
    client.close();
  }
  return {
    selected: session.profile ?? null,
    connectedSocket: client.socketPath ?? null,
    profiles: (await session.profiles()).map(({ directory, name: title, running }) => ({
      profile: directory,
      name: title,
      running,
    })),
  };
}
