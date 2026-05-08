export default {
  appName: "MIN",
  auth: {
    login: "Уваход", register: "Рэгістрацыя", username: "Імя карыстальніка", password: "Пароль",
    noAccount: "Няма акаўнта?", hasAccount: "Ужо ёсць акаўнт?", loginButton: "Увайсці",
    registerButton: "Зарэгістравацца", loginSuccess: "З вяртаннем!", registerSuccess: "Акаўнт створаны!", logout: "Выйсці",
  },
  errors: {
    userExists: "Гэта імя карыстальніка ўжо занята", invalidCredentials: "Няправільнае імя карыстальніка або пароль",
    connectionError: "Памылка злучэння.", requiredField: "Гэта поле абавязковае",
    tryAgainLater: "Паспрабуйце пазней.", encryptionFailed: "Памылка шыфравання.", noEncryptionKeys: "У карыстальніка няма ключоў шыфравання.",
    groupKeyError: "Памылка атрымання ключа групы.", errorAddingMember: "Памылка пры даданні ўдзельніка.",
  },
  chat: {
    selectChat: "Выберыце чат, каб пачаць размову", typeMessage: "Увядзіце паведамленне...", away: "Адышоў", busy: "Заняты",
    newChat: "Новы чат", searchPlaceholder: "Пошук карыстальнікаў...", noUsersFound: "Карыстальнікі не знойдзены",
    alreadyExists: "Ужо ў кантактах", online: "У сетцы", offline: "Не ў сетцы", lastSeen: "Быў(ла) у сетцы",
    todayAt: "сёння ў", yesterdayAt: "учора ў", at: "у", minutesAgo: "хв. таму", hoursAgo: "г. таму", daysAgo: "дз. таму",
    edited: "Зменена", deletedMessage: "Паведамленне выдалена", yesterday: "Учора", edit: "Рэдагаваць", delete: "Выдаліць",
    createGroup: "Стварыць групу", groupName: "Назва групы", groupChat: "Групавы чат", encryptedMessage: "Зашыфраванае паведамленне",
    decryptionError: "Памылка расшыфроўкі", you: "Вы", reply: "Адказаць", replyingTo: "Адказ на", editGroup: "Налады групы",
    save: "Захаваць", members: "Удзельнікі", addMember: "Дадаць удзельніка", removeMember: "Выдаліць", leaveGroup: "Пакінуць групу",
    memberAdded: "Удзельнік паспяхова дададзены", memberRemoved: "Удзельнік паспяхова выдалены", fileTooLarge: "Файл занадта вялікі. Максімум 2.5 МБ",
    downloadFile: "Сцягнуць файл", saveImage: "Захаваць выяву", attachment: "Укладанне",
  },
  status: { online: "У сетцы", offline: "Не ў сетцы", away: "Адышоў", busy: "Заняты" },
  profile: {
    title: "Профіль", editProfile: "Рэдагаваць профіль", editDescription: "Абнавіце вашу асабістую інфармацыю",
    username: "Імя карыстальніка", usernameLocked: "Імя карыстальніка нельга змяніць", displayName: "Імя для адлюстравання",
    saveChanges: "Захаваць змены", updateSuccess: "Профіль паспяхова абноўлены", updateError: "Не ўдалося абнавіць профіль",
    security: "Бяспека", changePasswordDesc: "Абнавіце пароль для абароны акаўнта", changePassword: "Змяніць пароль",
    currentPassword: "Бягучы пароль", newPassword: "Новы пароль", confirmPassword: "Пацвердзіце новы пароль",
    updatePassword: "Абнавіць пароль", passwordChanged: "Пароль паспяхова зменены", passwordError: "Не ўдалося змяніць пароль",
    clickToChangeAvatar: "Націсніце на іконку камеры, каб змяніць аватар", invalidImageType: "Калі ласка, выберыце выяву",
    imageTooLarge: "Выява занадта вялікая. Максімальны памер 1 МБ", avatarNotImplemented: "Загрузка аватара часова недаступная",
  },
  common: { loading: "Загрузка...", cancel: "Скасаваць", saving: "Захаванне..." },
  about: { title: "Пра праграму", description: "MIN — гэта хуткі і бяспечны месенджар з падтрымкай End-to-End шыфравання.", developer: "Распрацоўшчык: @VictorNagibator", version: "Версія: 1.0.0" }
};