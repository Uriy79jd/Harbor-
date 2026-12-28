"""Draws the emoji of Harbor's keyboard from Noto Color Emoji (SIL Open Font License) into one picture: overlay/system/etc/harbor/emoji.png and emoji (their order)."""
import sys
from PIL import Image, ImageDraw, ImageFont
GROUPS = [
 "😀😃😄😁😆😅😂🤣🥲😊😇🙂🙃😉😌😍🥰😘😗😙😚😋😛😝😜🤪🤨🧐🤓😎🥸🤩🥳😏😒😞😔😟😕🙁😣😖😫😩🥺😢😭😤😠😡🤬🤯😳🥵🥶😱😨😰😥😓🤗🤔🤭🤫🤥😶😐😑😬🙄😯😦😧😮😲🥱😴🤤😪😵🤐🥴🤢🤮🤧😷🤒🤕🤑🤠😈👿👹👺🤡💩👻💀👽👾🤖🎃😺😸😹😻😼😽🙀😿😾",
 "👋🤚🖐✋🖖👌🤌🤏✌🤞🤟🤘🤙👈👉👆👇☝👍👎✊👊🤛🤜👏🙌👐🤲🤝🙏✍💅🤳💪👀👂👃🧠🫀👄💋👶🧒👦👧🧑👨👩🧓👴👵👮🕵💂👷🤴👸🦸🦹🧙🧚🧛🧜🧟💃🕺🏃🚶🧍👫👪",
 "❤🧡💛💚💙💜🖤🤍🤎💔❣💕💞💓💗💖💘💝💟💯💢💥💫💦💨💬💭💤✨⭐🌟🔥🎉🎊🎈🎁✅❌❗❓⚡☀🌙🌈☁❄☔🌊",
 "🐶🐱🐭🐹🐰🦊🐻🐼🐨🐯🦁🐮🐷🐸🐵🙈🙉🙊🐔🐧🐦🐤🦆🦅🦉🦇🐺🐗🐴🦄🐝🐛🦋🐌🐞🐜🕷🐢🐍🦎🐙🦑🦐🦀🐡🐠🐟🐬🐳🐋🦈🐊🐅🐆🦓🐘🐪🦒🐄🐎🐖🐑🐐🦌🐕🐈🐓🦃🦚🦜🦢🐇🐁🐿🦔🐾🌵🎄🌲🌳🌴🌱🌿🍀🍁🍂🍄💐🌷🌹🌺🌸🌼🌻🌍",
 "🍏🍎🍐🍊🍋🍌🍉🍇🍓🍒🍑🥭🍍🥥🥝🍅🥑🥦🥕🌽🌶🥔🍞🥐🥖🥨🧀🥚🍳🥞🥓🥩🍗🍖🌭🍔🍟🍕🥪🌮🌯🥗🍝🍜🍲🍛🍣🍱🍤🍙🍚🍦🍰🎂🍮🍭🍬🍫🍿🍩🍪🥛☕🍵🥤🧋🍺🍷🥂🧊",
 "⚽🏀🏈⚾🎾🏐🎱🏓🥊🎣🎿🏂🏋🏆🥇🎮🎲🎯🎳🎸🎹🥁🎤🎧🎬🎨🚗🚕🚌🏎🚓🚑🚒🚚🚲🛵🏍🚂✈🚀🛸🚁⛵🚤🚢⚓🏠🏢🏰🗽🎡🏖🏝🏔🌋🏕",
 "📱💻⌨🖥📷📸🎥📺⏰⌚💡🔦🔋🔌💸💵💰💳💎🔧🔨🔑🔒🔓🚪🛏🛁🧻🧼🛒📦📫✏📝📚📖📌📎✂🔍🔔🔕🎵🎶🏁🚩",
]
SIZE, WIDE = 72, 28
font = ImageFont.truetype(sys.argv[1], 109)
all_, seen, groups = [], set(), []
for g in GROUPS:
    row = [c for c in g if c not in seen and not seen.add(c) and font.getmask(c).getbbox()]
    groups.append(len(row)); all_ += row
tall = (len(all_) + WIDE - 1) // WIDE
out = Image.new("RGBA", (WIDE * SIZE, tall * SIZE))
for i, c in enumerate(all_):
    im = Image.new("RGBA", (136, 128)); ImageDraw.Draw(im).text((0, 0), c, font=font, embedded_color=True)
    b = im.getbbox(); im = im.crop(b); k = (SIZE - 4) / max(im.size); im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    out.paste(im, (i % WIDE * SIZE + (SIZE - im.width) // 2, i // WIDE * SIZE + (SIZE - im.height) // 2))
out.quantize(256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.FLOYDSTEINBERG).save("overlay/system/etc/harbor/emoji.png")
open("overlay/system/etc/harbor/emoji", "w").write(" ".join(map(str, groups)) + "\n" + "".join(all_) + "\n")
print(len(all_), "emoji,", out.size)
