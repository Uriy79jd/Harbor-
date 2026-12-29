"""What lies on the home screen until a person moves it: writes the list that SceneBoard reads at its first start (its own place for a maker's layout).
Apps that are not installed are left out by SceneBoard."""
import json

ICON = [1, 1]
PHONE = ("com.ohos.contacts", "entry", "com.ohos.contacts.MainAbility")
MESSAGES = ("com.ohos.mms", "entry", "com.ohos.mms.MainAbility")
BROWSER = ("app.harbor.browser", "browser", "MainAbility")
CAMERA = ("app.harbor.camera", "entry", "MainAbility")
GALLERY = ("com.ohos.photos", "phone_photos", "com.ohos.photos.MainAbility")
MUSIC = ("ohos.samples.distributedmusicplayer", "entry", "ohos.samples.distributedmusicplayer.MainAbility")
SETTINGS = ("com.ohos.settings", "phone", "com.ohos.settings.MainAbility")
CALENDAR = ("com.ohos.calendar", "entry", "MainAbility")
CLOCK = ("com.ohos.clock", "phone", "com.ohos.clock.phone")
NOTES = ("app.harbor.notes", "entry", "MainAbility")
WEATHER = ("com.ohos.weather", "entry", "EntryAbility")
CALCULATOR = ("app.harbor.calculator", "phone", "MainAbility")
FILES = ("com.ohos.filemanager", "phone", "MainAbility")
RECORDER = ("com.ohos.soundrecorder", "phone", "MainAbility")
STORE = ("org.oniroproject.oniro_appstore", "entry", "EntryAbility")
FLASHLIGHT = ("com.huawei.ohos.superbrightflashlight", "entry", "EntryAbility")
VIDEOS = ("com.ohos.players", "phone", "MainAbility")
CONTACTS = ("com.ohos.contacts", "entry", "com.ohos.contacts.EntryAbility")
KEYBOARD = ("dev.patrickgold.florisboard", "entry", "EntryAbility")
TIPS = ("com.ohos.tips", "entry", "EntryAbility")

DOCK, DESKTOP = -101, -100


def app(which, column, row=None, page=None):
    bundle, module, ability = which
    item = {"bundleName": bundle, "moduleName": module, "abilityName": ability, "typeId": 0, "column": column}
    return {**item, "container": DOCK} if row is None else {**item, "container": DESKTOP, "area": ICON, "page": page, "row": row}


def widget(which, name, ability, size, wide, high, column, row, page, clear=False):
    return {"bundleName": which[0], "moduleName": which[1], "abilityName": ability, "cardName": name, "cardDimension": size, "formConfigAbility": "",
            "isTransparent": clear, "container": DESKTOP, "typeId": 1, "area": [wide, high], "page": page, "row": row, "column": column}


def folder(key, name, apps, column, row, page):
    inside = [{"bundleName": b, "moduleName": m, "abilityName": a, "typeId": 0, "area": ICON, "container": key, "page": i // 9, "row": i % 9 // 3, "column": i % 3}
              for i, (b, m, a) in enumerate(apps)]
    return {"typeId": 3, "folderId": key, "folderName": name, "container": DESKTOP, "area": [2, 2], "page": page, "row": row, "column": column,
            "layoutInfo": [inside]}


ALL = [app(a, i) for i, a in enumerate((PHONE, MESSAGES, BROWSER, CAMERA))] + [
    widget(WEATHER, "ClockWeather", "WeatherFormAbility", 3, 4, 2, 0, 0, 0, True),
    widget(WEATHER, "WeatherSquare", "WeatherFormAbility", 2, 2, 2, 0, 3, 0),
    app(GALLERY, 2, 3, 0), app(MUSIC, 3, 3, 0),
    app(NOTES, 2, 4, 0), app(CALCULATOR, 3, 4, 0),
    app(STORE, 0, 5, 0), app(WEATHER, 1, 5, 0), app(CALENDAR, 2, 5, 0), app(SETTINGS, 3, 5, 0),
    folder("harbor_tools", "Tools", (CLOCK, FILES, RECORDER, FLASHLIGHT, VIDEOS, TIPS), 0, 0, 1),
    app(CONTACTS, 2, 0, 1), app(KEYBOARD, 3, 0, 1),
]


def write(path):
    with open(path, "w") as f:
        json.dump({"layoutDescription": {"pageCount": 2, "row": 6, "column": 4, "maxPage": 18, "maxForm": 80}, "layoutInfo": ALL}, f, indent=1)
