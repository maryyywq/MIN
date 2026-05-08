export default {
  appName: "MIN",
  auth: {
    login: "Кіру", register: "Тіркелу", username: "Пайдаланушы аты", password: "Құпиясөз",
    noAccount: "Аккаунт жоқ па?", hasAccount: "Аккаунт бар ма?", loginButton: "Кіру",
    registerButton: "Тіркелу", loginSuccess: "Қайта оралуыңызбен!", registerSuccess: "Аккаунт құрылды!", logout: "Шығу",
  },
  errors: {
    userExists: "Бұл пайдаланушы аты бос емес", invalidCredentials: "Пайдаланушы аты немесе құпиясөз қате",
    connectionError: "Қосылу қатесі.", requiredField: "Бұл өрісті толтыру міндетті",
    tryAgainLater: "Кейінірек қайталаңыз.", encryptionFailed: "Шифрлау қатесі.", noEncryptionKeys: "Пайдаланушыда шифрлау кілттері жоқ.",
    groupKeyError: "Топ кілтін алу қатесі.", errorAddingMember: "Қатысушыны қосу қатесі.",
  },
  chat: {
    selectChat: "Сөйлесуді бастау үшін чатты таңдаңыз", typeMessage: "Хабарлама жазыңыз...", away: "Кетіп қалды", busy: "Бос емес",
    newChat: "Жаңа чат", searchPlaceholder: "Пайдаланушыларды іздеу...", noUsersFound: "Пайдаланушылар табылмады",
    alreadyExists: "Контактілерде бар", online: "Желіде", offline: "Желіде емес", lastSeen: "Желіде болды",
    todayAt: "бүгін", yesterdayAt: "кеше", at: "уақыты:", minutesAgo: "мин. бұрын", hoursAgo: "сағ. бұрын", daysAgo: "күн бұрын",
    edited: "Өзгертілді", deletedMessage: "Хабарлама жойылды", yesterday: "Кеше", edit: "Өңдеу", delete: "Жою",
    createGroup: "Топ құру", groupName: "Топ атауы", groupChat: "Топтық чат", encryptedMessage: "Шифрланған хабарлама",
    decryptionError: "Шифрды ашу қатесі", you: "Сіз", reply: "Жауап беру", replyingTo: "Жауап", editGroup: "Топ параметрлері",
    save: "Сақтау", members: "Қатысушылар", addMember: "Қатысушыны қосу", removeMember: "Жою", leaveGroup: "Топтан шығу",
    memberAdded: "Қатысушы сәтті қосылды", memberRemoved: "Қатысушы сәтті жойылды", fileTooLarge: "Файл тым үлкен. Максимум 2.5 МБ",
    downloadFile: "Файлды жүктеу", saveImage: "Суретті сақтау", attachment: "Тіркеме",
  },
  status: { online: "Желіде", offline: "Желіде емес", away: "Кетіп қалды", busy: "Бос емес" },
  profile: {
    title: "Профиль", editProfile: "Профильді өңдеу", editDescription: "Жеке ақпаратыңызды жаңартыңыз",
    username: "Пайдаланушы аты", usernameLocked: "Пайдаланушы атын өзгерту мүмкін емес", displayName: "Көрсетілетін аты",
    saveChanges: "Өзгерістерді сақтау", updateSuccess: "Профиль сәтті жаңартылды", updateError: "Профильді жаңарту мүмкін болмады",
    security: "Қауіпсіздік", changePasswordDesc: "Аккаунтты қорғау үшін құпиясөзді жаңартыңыз", changePassword: "Құпиясөзді өзгерту",
    currentPassword: "Ағымдағы құпиясөз", newPassword: "Жаңа құпиясөз", confirmPassword: "Жаңа құпиясөзді растаңыз",
    updatePassword: "Құпиясөзді жаңарту", passwordChanged: "Құпиясөз сәтті өзгертілді", passwordError: "Құпиясөзді өзгерту мүмкін болмады",
    clickToChangeAvatar: "Аватарды өзгерту үшін камера белгішесін басыңыз", invalidImageType: "Суретті таңдаңыз",
    imageTooLarge: "Сурет тым үлкен. Максималды өлшемі 1 МБ", avatarNotImplemented: "Аватарды жүктеу уақытша қолжетімсіз",
  },
  common: { loading: "Жүктелуде...", cancel: "Бас тарту", saving: "Сақталуда..." },
  about: { title: "Қосымша туралы", description: "MIN — бұл End-to-End шифрлауы бар жылдам әрі қауіпсіз мессенджер.", developer: "Әзірлеуші: @VictorNagibator", version: "Нұсқа: 1.0.0" }
};