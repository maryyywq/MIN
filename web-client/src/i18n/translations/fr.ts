export default {
  appName: "MIN",
  auth: {
    login: "Connexion", register: "S'inscrire", username: "Nom d'utilisateur", password: "Mot de passe",
    noAccount: "Pas de compte ?", hasAccount: "Déjà un compte ?", loginButton: "Se connecter",
    registerButton: "S'inscrire", loginSuccess: "Bon retour !", registerSuccess: "Compte créé !", logout: "Se déconnecter",
  },
  errors: {
    userExists: "Ce nom d'utilisateur est déjà pris", invalidCredentials: "Nom d'utilisateur ou mot de passe incorrect",
    connectionError: "Erreur de connexion.", requiredField: "Ce champ est requis",
    tryAgainLater: "Veuillez réessayer plus tard.", encryptionFailed: "Échec du chiffrement.", noEncryptionKeys: "L'utilisateur n'a pas de clés de chiffrement.",
    groupKeyError: "Erreur de clé de groupe.", errorAddingMember: "Erreur lors de l'ajout du membre.",
  },
  chat: {
    selectChat: "Sélectionnez un chat pour commencer", typeMessage: "Écrivez un message...", away: "Absent", busy: "Occupé",
    newChat: "Nouveau chat", searchPlaceholder: "Rechercher des utilisateurs...", noUsersFound: "Aucun utilisateur trouvé",
    alreadyExists: "Déjà dans les contacts", online: "En ligne", offline: "Hors ligne", lastSeen: "Vu(e) le",
    todayAt: "aujourd'hui à", yesterdayAt: "hier à", at: "à", minutesAgo: "il y a qqs min", hoursAgo: "il y a qqs h", daysAgo: "il y a qqs j",
    edited: "Modifié", deletedMessage: "Message supprimé", yesterday: "Hier", edit: "Modifier", delete: "Supprimer",
    createGroup: "Créer un groupe", groupName: "Nom du groupe", groupChat: "Chat de groupe", encryptedMessage: "Message chiffré",
    decryptionError: "Erreur de déchiffrement", you: "Vous", reply: "Répondre", replyingTo: "En réponse à", editGroup: "Paramètres du groupe",
    save: "Enregistrer", members: "Membres", addMember: "Ajouter un membre", removeMember: "Retirer", leaveGroup: "Quitter le groupe",
    memberAdded: "Membre ajouté avec succès", memberRemoved: "Membre retiré avec succès", fileTooLarge: "Le fichier est trop volumineux (2.5 Mo max)",
    downloadFile: "Télécharger le fichier", saveImage: "Enregistrer l'image", attachment: "Pièce jointe",
  },
  status: { online: "En ligne", offline: "Hors ligne", away: "Absent", busy: "Occupé" },
  profile: {
    title: "Profil", editProfile: "Modifier le profil", editDescription: "Mettez à jour vos informations",
    username: "Nom d'utilisateur", usernameLocked: "Le nom d'utilisateur ne peut pas être modifié", displayName: "Nom d'affichage",
    saveChanges: "Enregistrer", updateSuccess: "Profil mis à jour avec succès", updateError: "Échec de la mise à jour",
    security: "Sécurité", changePasswordDesc: "Mettez à jour votre mot de passe", changePassword: "Changer le mot de passe",
    currentPassword: "Mot de passe actuel", newPassword: "Nouveau mot de passe", confirmPassword: "Confirmez le mot de passe",
    updatePassword: "Mettre à jour le mot de passe", passwordChanged: "Mot de passe modifié", passwordError: "Échec de la modification",
    clickToChangeAvatar: "Cliquez sur l'icône pour changer d'avatar", invalidImageType: "Veuillez sélectionner une image",
    imageTooLarge: "L'image est trop volumineuse. Maximum 1 Mo", avatarNotImplemented: "Upload d'avatar indisponible",
  },
  common: { loading: "Chargement...", cancel: "Annuler", saving: "Enregistrement..." },
  about: { title: "À propos", description: "MIN est une messagerie rapide et sécurisée avec un chiffrement de bout en bout.", developer: "Développeur : @VictorNagibator", version: "Version : 1.0.0" }
};