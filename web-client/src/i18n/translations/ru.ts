export default {
  appName: "MIN",
  auth: {
    login: "Вход", register: "Регистрация", username: "Имя пользователя", password: "Пароль",
    noAccount: "Нет аккаунта?", hasAccount: "Уже есть аккаунт?", loginButton: "Войти",
    registerButton: "Зарегистрироваться", loginSuccess: "С возвращением!", registerSuccess: "Аккаунт создан!", logout: "Выйти",
  },
  errors: {
    userExists: "Это имя пользователя уже занято", invalidCredentials: "Неверное имя пользователя или пароль",
    connectionError: "Ошибка соединения. Попробуйте позже.", requiredField: "Это поле обязательно для заполнения",
    tryAgainLater: "Попробуйте позже.", encryptionFailed: "Ошибка шифрования.", noEncryptionKeys: "У пользователя нет ключей шифрования.",
    groupKeyError: "Ошибка получения ключа группы.", errorAddingMember: "Ошибка при добавлении участника.",
  },
  chat: {
    selectChat: "Выберите чат, чтобы начать общение", typeMessage: "Введите сообщение...", away: "Отошёл", busy: "Занят",
    newChat: "Новый чат", searchPlaceholder: "Поиск пользователей...", noUsersFound: "Пользователи не найдены",
    alreadyExists: "Уже в контактах", online: "В сети", offline: "Не в сети", lastSeen: "Был(а) в сети",
    todayAt: "сегодня в", yesterdayAt: "вчера в", at: "в", minutesAgo: "мин. назад", hoursAgo: "ч. назад", daysAgo: "дн. назад",
    edited: "Изменено", deletedMessage: "Сообщение удалено", yesterday: "Вчера", edit: "Редактировать", delete: "Удалить",
    createGroup: "Создать группу", groupName: "Название группы", groupChat: "Групповой чат", encryptedMessage: "Зашифрованное сообщение",
    decryptionError: "Ошибка расшифровки", you: "Вы", reply: "Ответить", replyingTo: "Ответ на", editGroup: "Настройки группы",
    save: "Сохранить", members: "Участники", addMember: "Добавить участника", removeMember: "Удалить", leaveGroup: "Покинуть группу",
    memberAdded: "Участник успешно добавлен", memberRemoved: "Участник успешно удален", fileTooLarge: "Файл слишком большой. Максимум 2.5 МБ",
    downloadFile: "Скачать файл", saveImage: "Сохранить картинку", attachment: "Вложение", groupCreated: "Группа успешно создана",
  },
  status: { online: "В сети", offline: "Не в сети", away: "Отошёл", busy: "Занят" },
  profile: {
    title: "Профиль", editProfile: "Редактировать профиль", editDescription: "Обновите вашу личную информацию",
    username: "Имя пользователя", usernameLocked: "Имя пользователя нельзя изменить", displayName: "Отображаемое имя",
    saveChanges: "Сохранить изменения", updateSuccess: "Профиль успешно обновлён", updateError: "Не удалось обновить профиль",
    security: "Безопасность", changePasswordDesc: "Обновите пароль для защиты аккаунта", changePassword: "Сменить пароль",
    currentPassword: "Текущий пароль", newPassword: "Новый пароль", confirmPassword: "Подтвердите новый пароль",
    updatePassword: "Обновить пароль", passwordChanged: "Пароль успешно изменён", passwordError: "Не удалось изменить пароль",
    clickToChangeAvatar: "Нажмите на иконку камеры, чтобы изменить аватар", invalidImageType: "Пожалуйста, выберите изображение",
    imageTooLarge: "Изображение слишком большое. Максимальный размер 1 МБ", avatarNotImplemented: "Загрузка аватара временно недоступна",
  },
  common: { loading: "Загрузка...", cancel: "Отмена", saving: "Сохранение..." },
  about: {
    title: "О приложении",
    description: "MIN — это быстрый и безопасный мессенджер с поддержкой End-to-End шифрования.",
    developer: "Разработчик: @VictorNagibator",
    version: "Версия: 1.0.0"
  }
};